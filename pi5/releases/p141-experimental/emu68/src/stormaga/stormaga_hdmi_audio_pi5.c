/* SPDX-License-Identifier: GPL-2.0-or-later
 * BCM2712 HDMI0 stereo audio, isolated from VideoCore5 RTG.
 * Register layout / polling interface independently implemented from
 * Circle hdmisoundbasedevice.cpp (20bc3101116de089a9a6deb6d5d909725cbf26be)
 * and Linux vc4 HDMI audio. Reuses AGA-STORM's free packet slot policy.
 * No HVS writes, DMA allocations, HDMI timing/PHY changes or guest MMIO.
 */
#include <stdint.h>
#include "support.h"
#include "mmu.h"
#include "bcm2712_rp1.h"
#include "p78_hdmi_pcm.h"
#define HD_PA UINT64_C(0x107c720000)
extern uint32_t bcm2712_hdmi_port;
#define HDMI_PA (UINT64_C(0x107c701400)+bcm2712_hdmi_port*0x5000u)
#define PKT_PA (UINT64_C(0x107c703800)+bcm2712_hdmi_port*0x5000u)
#define HVS_PA UINT64_C(0x107c580000)
#define HD BCM2712_PA_TO_KVA(HD_PA)
#define HDMI BCM2712_PA_TO_KVA(HDMI_PA)
#define PKT BCM2712_PA_TO_KVA(PKT_PA)
#define HVS ((uintptr_t)0xf4580000u)
#define MAI_CTL (HD+0x10u+bcm2712_hdmi_port*0x20u)
#define MAI_THR (HD+0x14u+bcm2712_hdmi_port*0x20u)
#define MAI_FMT (HD+0x18u+bcm2712_hdmi_port*0x20u)
#define MAI_DATA (HD+0x1cu+bcm2712_hdmi_port*0x20u)
#define MAI_SMP (HD+0x20u+bcm2712_hdmi_port*0x20u)
#define PACKET_CFG (HDMI+0xc4u)
#define PACKET_STATUS (HDMI+0xccu)
#define AUDIO_ENABLE (1u<<3)
#define FIFO_FULL (1u<<11)
#define CLEAR_FLAGS ((1u<<15)|(1u<<2)|(1u<<1))
#define RUN_CTL ((2u<<4)|(1u<<12)|(1u<<13)|AUDIO_ENABLE)
#define NFRAMES 4096u
#define PREFILL 1024u
static int16_t pcm_ring[NFRAMES][2];
static uint32_t wr_pos,rd_pos,prepared,pixel_hz;
static unsigned hvs_d;
volatile uint32_t p79_clock_hz,p79_pcm_nonzero,p79_packet_status,p80_clock_diag;
volatile uint32_t p81_measured_id,p81_measured_hz,p81_nominal_id,p81_nominal_hz;
volatile uint32_t p78_audio_state,p78_audio_frames,p78_audio_underruns,p78_audio_drops,p78_audio_errors;
extern int stormaga_hdmi_p46_firmware_read(uint32_t,uint32_t,uint32_t*,uint32_t*);
/* P83: capture the active firmware HDMI display geometry, not clock-ID 13.
 * The boot config selects CEA-861 VIC 19 (720p50). Verify geometry before
 * enabling audio; the video mode itself defines the 74.25 MHz TMDS clock.
 */

extern uint32_t stormaga_hdmi_p84_canvas_wh(void);
volatile uint32_t p84_avi_header,p84_avi_vic,p84_avi_status,p84_canvas_wh,p84_mode_hz;
/* P86: independent Astra review: packet payload and MAI progress telemetry.
 * MMIO reads are bounded to prepare/start; samples use a low-rate counter.
 * No write to existing VideoCore5 RTG/HVS/AVI packet slots. */
volatile uint32_t p86_avi_word0,p86_avi_word1,p86_avi_word2,p86_avi_check;
volatile uint32_t p86_audio_cfg,p86_audio_status,p86_mai_ctl,p86_n,p86_cts,p86_mai_writes;
/* P87: CPU2 mixer return counters and current HDMI ring level;
 * output behavior unchanged. */
volatile uint32_t p87_audio_lines,p87_audio_returned,p87_audio_full16,p87_audio_pull_calls;
volatile uint32_t p87_ring_fill;


/* P85: Linux VC4_HDMI_PACKET_STRIDE = 0x24, not 0x28 or 0x40.
 * HDMI AVI InfoFrame is type 0x82 -> slot 2. Slot starts at PKT+0x48.
 * HDMI packet RAM packing is 3 bytes/word + 4 bytes/word for each
 * group of seven input bytes. Header HB0..HB2 occupy first word at 0x48.
 * AVI video identification code (DB4, buffer index 7) sits at 0x50.
 * P84 accidentally read the header at 0x50 and the VIC at 0x58.
 * Firmware owns packet RAM; inspect READ ONLY.
 */
#define P85_AVI_SLOT_OFFSET (2u*0x24u)
#define P85_AVI_HEADER_OFFSET (P85_AVI_SLOT_OFFSET+0u)
#define P85_AVI_VIC_OFFSET    (P85_AVI_SLOT_OFFSET+8u)
static int wait_slot2(unsigned wanted){
    const uint64_t start=bcm2712_cntpct(),budget=bcm2712_cntfrq()/10u;
    while(((rd32le(PACKET_STATUS)>>2)&1u)!=wanted)if(bcm2712_cntpct()-start>=budget)return -1;
    return 0;
}
/* P134: the kernel has set the HDMI mode itself: tell the screen (AVI InfoFrame) and the sound clock */
void stormaga_hdmi_audio_mode_p134(uint32_t w,uint32_t h,uint32_t hz){
    static const struct { uint16_t w,h; uint8_t hz,vic; } m[]={{1280,720,50,19},{1280,720,60,4},{1920,1080,50,31},{1920,1080,60,16},{640,480,60,1}};
    unsigned vic=0u;
    for(unsigned i=0;i<sizeof m/sizeof m[0];i++)if(m[i].w==w && m[i].h==h && m[i].hz==hz)vic=m[i].vic;
    const uintptr_t s=PKT+P85_AVI_SLOT_OFFSET; uint8_t b[17]; unsigned sum=0u;
    for(unsigned i=0;i<17u;i++){ const unsigned g=i/7u,k=i%7u; b[i]=(uint8_t)(rd32le(s+4u*(g*2u+(k<3u?0u:1u)))>>(8u*(k<3u?k:k-3u))); }
    if(b[0]!=0x82u || b[1]!=2u || b[2]!=13u){ for(unsigned i=0;i<17u;i++)b[i]=0u; b[0]=0x82u; b[1]=2u; b[2]=13u; b[4]=0x10u; b[6]=0x08u; }
    else if(!(b[7]&127u) && !(b[6]&0x0cu))b[6]|=0x08u;          /* a PC mode was full range by default, a TV mode is not */
    b[5]=(uint8_t)((b[5]&0xc0u)|(w*3u==h*4u?0x18u:0x28u)); b[7]=(uint8_t)vic; b[8]&=0xf0u; b[3]=0u;
    for(unsigned i=0;i<17u;i++)sum+=b[i];
    b[3]=(uint8_t)(0u-sum);
    wr32le(PACKET_CFG,rd32le(PACKET_CFG)&~(1u<<2)); (void)wait_slot2(0u);
    for(unsigned g=0;g<5u;g++){
        uint32_t lo=0u,hi=0u;
        for(unsigned k=0;k<7u;k++)if(g*7u+k<17u){ if(k<3u)lo|=(uint32_t)b[g*7u+k]<<(8u*k); else hi|=(uint32_t)b[g*7u+k]<<(8u*(k-3u)); }
        if(g*2u+1u<9u || !g){ wr32le(s+8u*g,lo); wr32le(s+8u*g+4u,hi); }
    }
    wr32le(PACKET_CFG,rd32le(PACKET_CFG)|(1u<<16)|(1u<<2)); (void)wait_slot2(1u);
    kprintf("[P134] HDMI %ux%u at %u Hz, VIC %u\n",w,h,hz,vic);
}
static uint32_t p84_read_mode_pixel_hz(void){
    /* Linux packet RAM encoding: 7 InfoFrame bytes in two 32-bit words.
     * AVI v2 is 3 header + 1 checksum + 13 payload = 17 bytes.
     * Do not reject on checksum in this instrumentation pass; a raw
     * checksum anomaly must be distinguished from transport inactivity. */
    uint32_t avi_words[6];
    for(unsigned i=0u;i<6u;i++)
        avi_words[i]=rd32le(PKT+P85_AVI_SLOT_OFFSET+4u*i);
    const uint32_t header=avi_words[0]&0x00ffffffu;
    const uint32_t reg=avi_words[2];
    const uint32_t status=rd32le(PACKET_STATUS);
    unsigned checksum=0u;
    for(unsigned i=0u;i<17u;i++){
        const unsigned group=i/7u,within=i%7u;
        const uint32_t word=avi_words[group*2u+(within<3u?0u:1u)];
        checksum+=(word>>(8u*(within<3u?within:within-3u)))&255u;
    }
    p86_avi_word0=avi_words[0];p86_avi_word1=avi_words[1];p86_avi_word2=avi_words[2];
    p86_avi_check=checksum&255u;
    const uint32_t vic=reg&0x7fu;
    p84_avi_header=header;p84_avi_vic=vic;p84_avi_status=status;
    if(header!=0x000d0282u || !(status&(1u<<2)))return 0u;
    /* CEA-861 HDMI VIC (all clocks Hz). No unsupported modes guessed. */
    switch(vic){
      case 1u: return 25175000u;  /* 640x480p60 */
      case 2u:case 3u:case 17u:case 18u: return 27000000u;
      case 4u:case 19u:case 32u:case 33u:case 34u:return 74250000u;
      case 16u:case 31u:return 148500000u;
      case 93u:case 94u:case 95u:case 98u:
      case 99u:case 100u:return 297000000u;
      case 96u:case 97u:case 101u:case 102u:return 594000000u;
      default:return 0u;
    }
}


static inline int mapped(uintptr_t va,uint64_t pa){
    return mmu_virt2phys(va)==pa;
}
void stormaga_hdmi_audio_prepare(void){
    uint32_t id=0,clock=0;
    if(!mapped(HD,HD_PA)||!mapped(HD+0x20u,HD_PA+0x20u)||
       !mapped(HDMI,HDMI_PA)||!mapped(PKT+0x11cu,PKT_PA+0x11cu)||
       !mapped(HVS,HVS_PA)){p78_audio_state=1;return;}
    /* Pi5 upstream bcm2712 DT: HDMI clock ID 13; 14 is BVB.
     * Circle CMachineInfo::GetClockRate tries measured before nominal.
     * Do not reject an active HDMI audio encoder based on HVS beam mode:
     * the hardware cursor / RTG scanout is completely independent. */
    /* P82: the response ID must match the same HDMI clock ID as the request.
     * P81 incorrectly compared reply 13 with old requested ID 14, creating
     * artificial diagnostics 0707 and preventing MAI initialization. */
    const uint32_t hdmi_clock_id=13u;
    p81_measured_id=p81_measured_hz=0u;
    p81_nominal_id=p81_nominal_hz=0u;
    int rc=stormaga_hdmi_p46_firmware_read(0x00030047u,hdmi_clock_id,&id,&clock);
    p81_measured_id=id;p81_measured_hz=clock;
    /* Diagnostics: two byte-sized reasons, measured then nominal.
     * 01..06 = negative mailbox return; 07 = wrong returned ID;
     * 08 = invalid frequency; 00 = accepted. FF = not attempted. */
    unsigned measured=rc?(unsigned)(-rc):id!=hdmi_clock_id?7u:
                    (clock<1000000u || clock>2000000000u)?8u:0u;
    unsigned nominal=0xffu;
    p80_clock_diag=(measured<<8)|nominal;
    if(measured){
        id=clock=0;
        rc=stormaga_hdmi_p46_firmware_read(0x00030002u,hdmi_clock_id,&id,&clock);
        p81_nominal_id=id;p81_nominal_hz=clock;
        nominal=rc?(unsigned)(-rc):id!=hdmi_clock_id?7u:
                (clock<1000000u || clock>2000000000u)?8u:0u;
        p80_clock_diag=(measured<<8)|nominal;
    }
    /* P84: HDMI audio timing comes from the ACTUAL broadcast AVI VIC,
     * not the framebuffer size and not firmware PLL/HSM clock ID 13.
     * Preserve firmware HDMI/RTG/HVS/AVI registers; only read AVI slot.
     */
    p84_canvas_wh=stormaga_hdmi_p84_canvas_wh();
    const uint32_t mode_pixel_hz=p84_read_mode_pixel_hz();
    p84_mode_hz=mode_pixel_hz;
    if(!mode_pixel_hz){
        p79_clock_hz=0;
        p78_audio_state=24u; /* AVI missing/unrecognised; no guessed CTS */
        kprintf("[P84] No supported HDMI AVI mode, header=%06x VIC=%u pkt=%08x canvas=%08x\n",
                p84_avi_header,p84_avi_vic,p84_avi_status,p84_canvas_wh);
        return;
    }
    pixel_hz=mode_pixel_hz;p79_clock_hz=mode_pixel_hz;
    kprintf("[P84] HDMI0 CTS from AVI VIC %u = %uHz, canvas %08x; FW raw %uHz diag=%04x\n",
            p84_avi_vic,mode_pixel_hz,p84_canvas_wh,clock,p80_clock_diag);
    unsigned gen=rd32le(HVS)&255u;
    if(gen!=0x53u && gen!=0x54u){p78_audio_state=3;return;}
    hvs_d=gen==0x54u;
    p78_audio_state=5;
    __atomic_store_n(&prepared,1u,__ATOMIC_RELEASE);
    kprintf("[P84] HDMI0 audio prepared: pixel clock %u Hz, HVS %s\n",pixel_hz,hvs_d?"D0":"C0");
}
/* CPU2 single producer, CPU3 single consumer, acquire/release PCM queue. */
volatile int stormaga_audio_gain_p132=100;      /* percent, from the menu */
static inline int16_t loud(int v,int g){ if(g==100)return (int16_t)v; v=v*g/100; return (int16_t)(v>32767?32767:v<-32768?-32768:v); }
void stormaga_hdmi_audio_push(const int16_t *lr,unsigned n){
    const int g=stormaga_audio_gain_p132;
    if(!__atomic_load_n(&prepared,__ATOMIC_ACQUIRE))return;
    unsigned w=__atomic_load_n(&wr_pos,__ATOMIC_RELAXED);
    unsigned r=__atomic_load_n(&rd_pos,__ATOMIC_ACQUIRE);
    for(unsigned i=0;i<n;i++){
        if(w-r>=NFRAMES){++p78_audio_drops;continue;}
        pcm_ring[w&(NFRAMES-1u)][0]=loud(lr[2*i],g);
        pcm_ring[w&(NFRAMES-1u)][1]=loud(lr[2*i+1],g);
        ++w;
    }
    __atomic_store_n(&wr_pos,w,__ATOMIC_RELEASE);
}
/* Circle SetAudioInfoFrame: hardware audio identifier is slot 4.
 * Existing firmware slot is not a competing stream; replace ONLY the
 * audio packet and preserve all other packet bits. */
static int wait_packet(unsigned wanted){
    const uint64_t start=bcm2712_cntpct(),budget=bcm2712_cntfrq()/10u;
    do{
        uint32_t status=rd32le(PACKET_STATUS);
        p79_packet_status=status;
        if(!!(status&(1u<<4))==wanted)return 0;
        __asm__ volatile("yield");
    }while(bcm2712_cntpct()-start<budget);
    return -1;
}
static int start_audio(void){
    uint32_t cfg=rd32le(PACKET_CFG);
    p86_audio_cfg=cfg;p86_audio_status=rd32le(PACKET_STATUS);
    if(!(cfg&(1u<<16)))return -1; /* HDMI0 packets disabled */
    const uintptr_t ram=PKT+4u*0x24u;
    if(!mapped(ram+32u,PKT_PA+4u*0x24u+32u))return -4;
    wr32le(PACKET_CFG,cfg&~(1u<<4));
    if(wait_packet(0))return -5;
    wr32le(MAI_CTL,(1u<<0)|(1u<<9)|CLEAR_FLAGS);
    wr32le(MAI_SMP,2250u<<8); /* Circle BCM2712 fixed 108MHz / 48k */
    wr32le(MAI_FMT,(2u<<16)|(9u<<8));
    wr32le(MAI_THR,p78_mai_thr(hvs_d));
    wr32le(HDMI+0xa8u,(1u<<27)|(1u<<26)|3u);
    wr32le(HDMI+0xa4u,0x10u);
    wr32le(HDMI+0xc0u,(1u<<29)|(1u<<24)|(15u<<10)|3u);
    wr32le(HDMI+0xd0u,(1u<<24)|6144u);
    wr32le(HDMI+0xd4u,pixel_hz/1000u);
    wr32le(HDMI+0xd8u,pixel_hz/1000u);
    wr32le(ram,0x000a0184u);
    wr32le(ram+4u,0x00000170u);
    for(unsigned i=2u;i<9u;i++)wr32le(ram+4u*i,0u);
    wr32le(PACKET_CFG,rd32le(PACKET_CFG)|(1u<<4));
    if(wait_packet(1))return -6;
    wr32le(MAI_CTL,RUN_CTL);
    p86_mai_ctl=rd32le(MAI_CTL);
    p86_audio_cfg=rd32le(PACKET_CFG);
    p86_audio_status=rd32le(PACKET_STATUS);
    p86_n=rd32le(HDMI+0xd0u);
    p86_cts=rd32le(HDMI+0xd4u);
    return 0;
}
/* P136: at most max words for the FIFO, never a wait. 1: it took some. The core that has HDMI sound (3, or 2 while the
 * PowerPC runs) calls it again and again; the first call starts the sound. */
int stormaga_hdmi_audio_step(unsigned max){
    static unsigned tried,running,frame,channel,primed;
    static uint32_t total_writes;
    static int16_t lr[2];
    if(!running){
        if(tried||!__atomic_load_n(&prepared,__ATOMIC_ACQUIRE))return 0;
        tried=1u;
        const int rc=start_audio();
        if(rc){p78_audio_state=(uint32_t)(10-rc);return 0;}
        p78_audio_state=20; running=1u;
    }
    /* No HVS watchdog. VideoCore5 can switch modes without being
     * mistaken for a failed audio encoder. */
    unsigned done=0u;
    while(done<max){
        uint32_t ctl=rd32le(MAI_CTL);
        if(!(ctl&AUDIO_ENABLE)){p78_audio_state=22;running=0u;return 0;}
        if(ctl&CLEAR_FLAGS){++p78_audio_errors;wr32le(MAI_CTL,RUN_CTL|CLEAR_FLAGS);}
        if(ctl&FIFO_FULL)break;
        if(!channel){
            unsigned r=__atomic_load_n(&rd_pos,__ATOMIC_RELAXED);
            unsigned w=__atomic_load_n(&wr_pos,__ATOMIC_ACQUIRE);
            if(!primed && w-r>=PREFILL)primed=1;
            if(primed && w!=r){
                lr[0]=pcm_ring[r&(NFRAMES-1u)][0];
                lr[1]=pcm_ring[r&(NFRAMES-1u)][1];
                if(lr[0]||lr[1])++p79_pcm_nonzero;
                __atomic_store_n(&rd_pos,r+1u,__ATOMIC_RELEASE);
            }else{
                lr[0]=lr[1]=0;
                if(primed){++p78_audio_underruns;primed=0;}
            }
        }
        /* One 120ms quiet 500Hz triangle tone one second after
         * startup, independent of Paula, for HDMI path verification. */
        int16_t sample=lr[channel];
        const uint32_t n=p78_audio_frames;
        if(n>=48000u && n<53760u){
            int t=(int)((n-48000u)%96u);
            int tone=(t<48?t:96-t)*50-1200;
            unsigned edge=n-48000u;
            if(edge<240u)tone=tone*(int)edge/240;
            if(53760u-n<240u)tone=tone*(int)(53760u-n)/240;
            sample=(int16_t)tone;
        }
        wr32le(MAI_DATA,p78_iec958(sample,frame));
        if((++total_writes&255u)==0u){
            p86_mai_writes=total_writes;
            p86_mai_ctl=ctl;
            /* Snapshot SPSC positions only 1/256 writes, not per FIFO word. */
            const uint32_t w=__atomic_load_n(&wr_pos,__ATOMIC_ACQUIRE);
            const uint32_t r=__atomic_load_n(&rd_pos,__ATOMIC_RELAXED);
            p87_ring_fill=w-r;
        }
        channel^=1u;
        if(!channel){frame=(frame+1u)%192u;++p78_audio_frames;}
        ++done;
    }
    return done!=0u;
}
