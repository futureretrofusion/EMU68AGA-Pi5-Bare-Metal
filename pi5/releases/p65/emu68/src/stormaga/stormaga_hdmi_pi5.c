/* SPDX-License-Identifier: MPL-2.0
 * BCM2712 firmware-allocated HDMI framebuffer for upstream Emu68 StormAGA.
 * Reuses exact Pi5 mailbox protocol and validated scanout geometry from
 * the earlier hardware-displayed diagnostic firmware.
 * Only the renderer writes pixels; no HVS or RP1 PIO register pokes.
 */
#include <stdint.h>
#include <stddef.h>
#include "support.h"
#include "mmu.h"
#include "bcm2712_rp1.h"
#include "stormaga_pi5_video_blit.h"
#include "stormaga_hdmi_pi5.h"
#include "stormaga_usb_worker_p31.h"
#ifdef FRF_PI5_PI4_RTG_BACKEND
#include "frf_pi5_pi4_rtg_adapter_p38.h"
#include "frf_pi5_p61_display_owner.h"
#include "frf_pi5_p65_display_owner.h"
#include "frf_pi5_vc4shadow_p36.h"
#include "frf_pi5_p96_cursor_p39.h"
#include "frf_pi5_p51_dirty.h"
#include "frf_pi5_p64_rtg_async.h"
#include "frf_pi5_hvs_clock_p45.h"
#ifdef FRF_PI5_P40_DIAG
#include "frf_pi5_p40_p96_diag.h"
#endif
#endif

#define MBFULL UINT32_C(0x80000000)
#define MBEMPTY UINT32_C(0x40000000)
#define MBOK UINT32_C(0x80000000)
#define MB_CH 8u
#define MAX_PITCH 16384u
/* Upstream BCM2712 start.c explicitly RESERVES 0x3E000000..0x3FFFFFFF
 * for Pi5 VC firmware. M3.1 incorrectly excluded the entire video range.
 * Leave 0x3E000000..0x3E1FFFFF alone: telemetry, RP1 DMA, mailbox.
 * Firmware-authorised framebuffers from 0x3E200000..0x3FFFFFFF
 * are separate from 68k Fast RAM and eligible for mapping. */
#define PA_LIMIT UINT64_C(0x40000000)
#define VC_RESERVED_START UINT32_C(0x3e000000)
#define VC_SCRATCH_END UINT32_C(0x3e200000)
#define FB_SIZE_LIMIT UINT32_C(0x02800000)
typedef struct {
 uint32_t phys,size,w,h,pitch,depth,order;
 uintptr_t kva;
 uint32_t ready,frame_count;
} storm_hdmi_t;
static storm_hdmi_t hdmi;
#ifdef FRF_PI5_PI4_RTG_BACKEND
/* Guest writes the old Pi4 VideoCore.card's memory-mapped register file.
 * CPU2 uses THE SAME TTBR0 uncached mapping, NOT a guessed kernel VA.
 * Declared ready only after final post-relocation page verification. */
static volatile uint8_t *p39_hvs_guest;
static frf_pi5_pi4_rtg_adapter_p38_t p39_rtg_handoff;
static unsigned p39_native_owns;
static frf_p64_rtg_t p64_rtg;
/* Native AGA from a WHDLoad game is also stretched to firmware HDMI.
 * Once the first RTG desktop has appeared, render native game frames in
 * bounded slices too. Keep P62's original synchronous early Kickstart
 * path, so desktop boot sequence remains proven. */
static frf_p64_rtg_t p64_native;
static uint8_t p64_native_shadow[1024u];
#define P64_NATIVE_SOURCE UINT64_C(0x10000000)
static const uint8_t *p64_native_fetch(void *ctx,uint64_t guest,unsigned n){
    if(!ctx||guest<P64_NATIVE_SOURCE ||
       guest-P64_NATIVE_SOURCE+n>UINT64_C(915200))return NULL;
    return (const uint8_t*)ctx+(guest-P64_NATIVE_SOURCE);
}
/* One atomic pair prevents CPU2 reading a new sequence with the
 * previous screen-owner byte under concurrent guest mailbox updates.
 * upper 32 bits = generation, lower 2 bits = owner (1 native/2 RTG). */
static uint64_t p65_switch_word __attribute__((aligned(8)));
static frf_p65_owner_t p65_switch;
static unsigned p53_ena,p53_req;
void stormaga_hdmi_p53_irq(unsigned ena,unsigned req){p53_ena=ena;p53_req=req;}
void stormaga_hdmi_p49_owner(unsigned owner){
    if(owner!=1u && owner!=2u)return;
    /* CPU0 publishes the original P96 SetSwitch command before its
     * generation; CPU2 sees a FRESH ownership edge, not a sticky flag
     * carried over from an earlier game or SysInfo. */
    const uint64_t prior=__atomic_load_n(&p65_switch_word,__ATOMIC_RELAXED);
    const uint64_t next=((uint64_t)((uint32_t)(prior>>32u)+1u)<<32u)|owner;
    __atomic_store_n(&p65_switch_word,next,__ATOMIC_RELEASE);
}
static unsigned p39_rtg_logged;
static unsigned p39_rtg_rendered;
static frf_p61_owner_t p61_owner;
static unsigned p39_rtg_invalid;
static unsigned p39_rtg_claims;
#ifdef FRF_PI5_P40_DIAG
static frf_p40_p96_diag_t p40_diag;
#ifdef FRF_PI5_P43_USB_DIAG
/* CPU2 snapshot; Core1 USB ring fields are byte-only SPSC values.
 * These measure the physical keyboard path, not fabricated key events. */
static struct {
    uint32_t rc,stage,err,ring_ready,detected,head,tail;
    uint32_t accepted,acks,icr_reads,irq_events,last_raw,waiting;
} p43_usb;
#endif
/* Readable as a single, persistent on-screen diagnostic strip after
 * Amiga Workbench paints; do not touch USB, HVS hardware or RDB. */
void stormaga_hdmi_p40_vc4_mem(uint32_t base,uint32_t size) {
    p40_diag.vc4_mem_base=base;
    p40_diag.vc4_mem_size=size;
}
#endif

void stormaga_hdmi_attach_p39(unsigned ready){
    p39_hvs_guest=ready?
       (volatile uint8_t*)(uintptr_t)FRF_P36_GUEST_HVS_VA:NULL;
    frf_pi5_pi4_rtg_init_p38(&p39_rtg_handoff,0u,0xfffe0000u,0xfffe0001u);
    p39_native_owns=0u;
    kprintf("[P39] guest P96 HVS shadow %s\n",ready?"ACTIVE":"DISABLED");
}
void stormaga_hdmi_hvs_tick_p39(unsigned line){
    if(!p39_hvs_guest)return;
    /* P45: the original VideoCore.card InitCard() samples bits 17:12
     * of DISPSTAT1 with interrupts disabled, then measures two transitions
     * against the 1 MHz timer. P44 left those bits CONSTANT, deadlocking
     * InitCard before any display-list selection. Keep the status clock
     * independent of guest IRQs; use the real ARM counter at the configured
     * HDMI 50 Hz and report the SAME height as the property mailbox.
     * Publish the full little-endian status atomically, not byte by byte. */
    (void)line;
    static uint64_t hvs_clock_freq;
    if(!hvs_clock_freq) hvs_clock_freq=bcm2712_cntfrq();
    const uint64_t ticks=bcm2712_cntpct();
    const unsigned height=hdmi.ready?hdmi.h:720u;
    const uint32_t status=frf_p45_hvs_status(ticks,hvs_clock_freq,height);
    *(volatile uint32_t*)(p39_hvs_guest+0x58u)=__builtin_bswap32(status);
#ifdef FRF_PI5_P40_DIAG
    if((line%312u)==311u && p40_diag.vbl<UINT32_MAX)
        ++p40_diag.vbl;
#endif
}
/* Authenticated guest graphics memory, not MMIO. A P96 driver pointer
 * cannot redirect the native renderer to RP1, BCM2712 HVS, reserved
 * USB worker SRAM or the VPU mailbox. */
static const uint8_t *p39_fetch_row(void *ctx,uint64_t guest,unsigned bytes){
    (void)ctx;
#ifdef FRF_PI5_P40_DIAG
    p40_diag.src_reject=0u;
#endif
    if(!p39_hvs_guest || !bytes ||
       guest<UINT64_C(0x02000000) ||
       guest>=UINT64_C(0xf0000000) ||
       guest+(uint64_t)bytes-1u>=UINT64_C(0xf0000000) ||
       guest+(uint64_t)bytes-1u<guest){
#ifdef FRF_PI5_P40_DIAG
        p40_diag.src_reject=1u;
#endif
        return NULL;
    }
    uint64_t pa=mmu_virt2phys((uintptr_t)guest);
    uint64_t last=mmu_virt2phys((uintptr_t)(guest+bytes-1u));
#ifdef FRF_PI5_P40_DIAG
    p40_diag.src_pa=(uint32_t)pa;
#endif
    if(pa==UINT64_MAX||last==UINT64_MAX||
       last!=pa+bytes-1u||
       pa<UINT64_C(0x02800000)||
       last>=UINT64_C(0x40000000)||
       (pa<UINT64_C(0x3e200000) &&
        last>=UINT64_C(0x3e000000)) ||
       (pa<(uint64_t)hdmi.phys+hdmi.size &&
        last>=(uint64_t)hdmi.phys)){
#ifdef FRF_PI5_P40_DIAG
        p40_diag.src_reject=2u;
#endif
        return NULL;
    }
    return (const uint8_t*)(uintptr_t)BCM2712_PA_TO_KVA(pa);
}
static int p39_probe_real_rtg(frf_p36_plane_t *plane){
    if(!p39_hvs_guest || !plane || !hdmi.ready)return 0;
#ifdef FRF_PI5_P40_DIAG
    if(frf_p40_probe_p96_shadow(&p40_diag,p39_hvs_guest,
               FRF_P36_SHADOW_LEN,plane)!=FRF_P40_VALID_PLANE)
        return 0;
#else
    if(!frf_p36_decode_primary(p39_hvs_guest,plane))return 0;
#endif
    if(plane->x>=hdmi.w||plane->y>=hdmi.h){
#ifdef FRF_PI5_P40_DIAG
        p40_diag.status=FRF_P40_UNSUPPORTED;
#endif
        return 0;
    }
    unsigned bytes=(unsigned)plane->src_w*plane->bpp;
    if(!bytes)return 0;
    /* Validate ENTIRE guest framebuffer BEFORE claiming display.
     * Reject a partially mapped plane without changing HDMI pixels. */
    for(unsigned y=0;y<plane->src_h;y++){
        if(!p39_fetch_row(NULL,(uint64_t)plane->source_guest+
                            (uint64_t)y*plane->pitch,bytes)){
#ifdef FRF_PI5_P40_DIAG
            p40_diag.status=FRF_P40_BAD_FB_MAP;
#endif
            return 0;
        }
    }
    return 1;
}
/* Exact Pi4 test-sourced pixel variation sampler for native claims. */
static int p39_native_picture(const uint32_t *f){
    return frf_visible_picture(f,800,286,0,800,0,285);
}
#endif

/* P21 diagnostic latch remains owned by the CPU2 video producer. */
static uint32_t diag_latched_v21[11];
static uint32_t diag_valid_v21;
static uint32_t diag_latched_v22[10];
static uint32_t diag_valid_v22;
static uint32_t diag_valid_p25;
static uint32_t diag_valid_p26;
static uint32_t diag_latched_p26[20];
static uint32_t diag_latched_p25[9];
/* P29 release: POST lives only during boot. Runtime diagnostics are
 * intentionally disabled so they cannot draw over the Amiga screen. */
static const uint32_t frf_diag_enabled_p29=0u;
static uint32_t frf_post_visible_p29=0u;
static uint32_t frf_post_complete_p29=0u;
static uint32_t frf_post_stage_p29=0u;
static uint64_t frf_post_start_p29=0u;
static uint32_t frf_usb_rc_p32=UINT32_C(0xffffff9c);
static uint32_t frf_usb_stage_p32,frf_usb_err_p32,frf_usb_ready_p32;
static void frf_post_hex_p32(uint32_t v,char h[9]) {
    for(int i=7;i>=0;i--){h[i]="0123456789ABCDEF"[v&15u];v>>=4;}
    h[8]=0;
}



static inline void pset(unsigned idx,uint32_t v){
    wr32le((uintptr_t)BCM2712_VPU_PROP_VA+(uintptr_t)idx*4u,v);
}
static inline uint32_t pget(unsigned idx){
    return rd32le((uintptr_t)BCM2712_VPU_PROP_VA+(uintptr_t)idx*4u);
}
static uint32_t mb32(uint32_t offset){return rd32le((uintptr_t)BCM2712_BCM2712_MBOX_VA+offset);}
static void mbwrite(uint32_t off,uint32_t v){wr32le((uintptr_t)BCM2712_BCM2712_MBOX_VA+off,v);}
static int mailbox_call(void){
    /* EXACT upstream BCM2712 property-mailbox convention. The image is
     * big-endian AArch64, but VPU property data and mailbox MMIO are LE. */
    const uint32_t bus=((uint32_t)BCM2712_VPU_PROP_PHYS &
                        ~UINT32_C(0xc0000000))|UINT32_C(0xc0000000);
    const uint32_t request=(bus&~15u)|MB_CH;
    __asm__ volatile("dsb sy":::"memory");
    for(unsigned i=0;i<16u;i++){
        if(mb32(0x18u)&MBEMPTY)break;
        (void)mb32(0x00u);
    }
    for(unsigned n=0;n<100000u;n++){
        if(!(mb32(0x38u)&MBFULL))break;
        __asm__ volatile("yield");
        if(n==99999u)return -1;
    }
    mbwrite(0x20u,request);
    __asm__ volatile("dsb sy":::"memory");
    for(unsigned n=0;n<200000u;n++){
        if(!(mb32(0x18u)&MBEMPTY)){
            const uint32_t reply=mb32(0x00u);
            if((reply&15u)==MB_CH){
                __asm__ volatile("dsb sy":::"memory");
                return pget(1u)==MBOK?0:-2;
            }
        }
        __asm__ volatile("yield");
    }
    return -3;
}
/* P46: physical firmware read-only property relay, CPU0 after HDMI
 * initialisation. The VPU sees only the reserved native scratch address.
 * Fan service uses native RP1 MMIO; no runtime VPU scratch on CPU2.
 * If a timed-out transaction might still be in flight, disable subsequent
 * relays rather than reusing that buffer. Match the exact reply token. */
int stormaga_hdmi_p46_firmware_read(uint32_t tag,uint32_t id,
                                  uint32_t *returned_id,uint32_t *value) {
    static unsigned poisoned;
    if(!hdmi.ready || poisoned || !returned_id || !value)return -1;
    const uint32_t token=((uint32_t)BCM2712_VPU_PROP_PHYS|0xc0000000u)|8u;
    const uint64_t budget=bcm2712_cntfrq()/50u;
    uint64_t start=bcm2712_cntpct();
    while(mb32(0x38u)&MBFULL) {
        if(bcm2712_cntpct()-start>=budget)return -2;
    }
    /* No unowned replies may be consumed or overwritten before launch. */
    if(!(mb32(0x18u)&MBEMPTY))return -3;
    pset(0u,32u);pset(1u,0u);pset(2u,tag);pset(3u,8u);
    pset(4u,0u);pset(5u,id);pset(6u,0u);pset(7u,0u);
    __asm__ volatile("dsb sy":::"memory");
    mbwrite(0x20u,token);
    start=bcm2712_cntpct();
    do {
        if(!(mb32(0x18u)&MBEMPTY)) {
            const uint32_t reply=mb32(0x00u);
            if(reply!=token){poisoned=1u;return -4;}
            __asm__ volatile("dsb sy":::"memory");
            if(pget(1u)!=MBOK || pget(2u)!=tag ||
                !(pget(4u)&MBOK) || (pget(4u)&65535u)<8u)return -5;
            *returned_id=pget(5u);*value=pget(6u);
            return 0;
        }
    }while(bcm2712_cntpct()-start<budget);
    poisoned=1u;
    return -6;
}
static int query(uint32_t tag,unsigned n,uint32_t *v1,uint32_t *v2){
    if(n<1u||n>2u)return -1;
    pset(0u,(6u+n)*4u);pset(1u,0u);
    pset(2u,tag);pset(3u,4u*n);pset(4u,0u);
    pset(5u,0u);pset(6u,0u);pset(7u,0u);
    if(mailbox_call() || !(pget(4u)&MBOK) ||
       (pget(4u)&65535u)<n*4u)return -2;
    if(v1)*v1=pget(5u);
    if(v2)*v2=n==2u?pget(6u):0u;
    return 0;
}
static int get_buffer(uint32_t *pa,uint32_t *length){
    pset(0u,32u);pset(1u,0u);pset(2u,0x00040001u);
    pset(3u,8u);pset(4u,4u);pset(5u,4096u);pset(6u,0u);pset(7u,0u);
    if(mailbox_call() || !(pget(4u)&MBOK) ||
       (pget(4u)&65535u)<8u)return -1;
    *pa=pget(5u);*length=pget(6u);
    return 0;
}
static int validate(uint32_t buspa,uint32_t size,uint32_t w,uint32_t h,
                    uint32_t pitch,uint32_t depth,uint32_t order){
    uint32_t phys=buspa&UINT32_C(0x3fffffff);
    uint32_t pxbytes=depth==16u?2u:depth==32u?4u:0u;
    if(!pxbytes||w<800u||h<572u||w>4096u||h>2160u||
       size==0u||size>FB_SIZE_LIMIT||(phys&15u)||phys<0x00200000u||
       (uint64_t)phys+size>PA_LIMIT||phys<UINT32_C(0x01000000)||
       (phys<VC_SCRATCH_END && (uint64_t)phys+size>VC_RESERVED_START)||
       pitch<pxbytes*w||
       pitch>MAX_PITCH||pitch%pxbytes||
       (uint64_t)pitch*h>size||order>1u)
        return -1;
    uintptr_t kva=BCM2712_PA_TO_KVA(phys);
    if(mmu_virt2phys(kva)!=(uintptr_t)phys ||
       mmu_virt2phys(kva+(uint64_t)pitch*h-1u)!=(uintptr_t)phys+(uint64_t)pitch*h-1u)
        return -2;
    return 0;
}
/* P50: BCM2712 firmware chooses the actual connector mode.
 * Never resize its scanout canvas to a fictional CEA mode. Query first,
 * then validate the returned allocation. No legacy modeset writes. */
int stormaga_hdmi_init(void) {
    uint32_t buspa=0,size=0,w=0,h=0,pitch=0,depth=0,order=0;
    uint32_t original_w=0,original_h=0;
    if(hdmi.ready)return 0;
    hdmi.ready=0u;
    if(query(0x00040003u,2u,&original_w,&original_h) ||
       get_buffer(&buspa,&size) ||
       query(0x00040003u,2u,&w,&h) ||
       query(0x00040005u,1u,&depth,0) ||
       query(0x00040008u,1u,&pitch,0) ||
       query(0x00040006u,1u,&order,0))return -1;
    kprintf("[P50] firmware canvas before allocation %ux%u, after %ux%u\\n",
            original_w,original_h,w,h);
    const int fb_valid=validate(buspa,size,w,h,pitch,depth,order);
    kprintf("[STORMAGA HDMI] mailbox: bus=%08x size=%u %ux%u pitch=%u depth=%u order=%u validate=%d\n",
            buspa,size,w,h,pitch,depth,order,fb_valid);
    if(fb_valid)return -2;
    uint32_t phys=buspa&UINT32_C(0x3fffffff);
    hdmi.phys=phys;hdmi.size=size;hdmi.w=w;hdmi.h=h;
    hdmi.pitch=pitch;hdmi.depth=depth;hdmi.order=order;
    hdmi.kva=BCM2712_PA_TO_KVA(phys);
    hdmi.frame_count=0u;
    uint32_t vw=0,vh=0,ox=0,oy=0;
    if(!query(0x00040004u,2u,&vw,&vh))
        kprintf("[P46] virtual framebuffer %ux%u (physical %ux%u)\n",vw,vh,w,h);
    if(!query(0x00040009u,2u,&ox,&oy))
        kprintf("[P46] virtual offset %u,%u\n",ox,oy);
    hdmi.ready=1u;
    kprintf("[STORMAGA HDMI] Firmware scanout %ux%u %ubpp pitch=%u phys=%08x\n",
            w,h,depth,pitch,phys);
    return 0;
}
#ifdef FRF_PI5_P44_RTG
void stormaga_hdmi_p44_dimensions(uint32_t *w,uint32_t *h) {
    if(w)*w=hdmi.ready?hdmi.w:0u;
    if(h)*h=hdmi.ready?hdmi.h:0u;
}
#endif
#define G(a,b,c,d,e,f,g) do { out[0]=a;out[1]=b;out[2]=c;out[3]=d;out[4]=e;out[5]=f;out[6]=g; } while(0)
static void glyph(char c,uint8_t out[7]) {
    for(unsigned n=0;n<7;n++) out[n]=0;
    if(c>='a'&&c<='z') c=(char)(c-('a'-'A'));
    switch(c) {
    case 'A': G(14,17,17,31,17,17,17);break;
    case 'B': G(30,17,17,30,17,17,30);break;
    case 'C': G(14,17,16,16,16,17,14);break;
    case 'D': G(30,17,17,17,17,17,30);break;
    case 'E': G(31,16,16,30,16,16,31);break;
    case 'F': G(31,16,16,30,16,16,16);break;
    case 'G': G(14,17,16,23,17,17,14);break;
    case 'H': G(17,17,17,31,17,17,17);break;
    case 'I': G(14,4,4,4,4,4,14);break;
    case 'J': G(7,2,2,2,18,18,12);break;
    case 'K': G(17,18,20,24,20,18,17);break;
    case 'L': G(16,16,16,16,16,16,31);break;
    case 'M': G(17,27,21,21,17,17,17);break;
    case 'N': G(17,25,21,19,17,17,17);break;
    case 'O': G(14,17,17,17,17,17,14);break;
    case 'P': G(30,17,17,30,16,16,16);break;
    case 'Q': G(14,17,17,17,21,18,13);break;
    case 'R': G(30,17,17,30,20,18,17);break;
    case 'S': G(15,16,16,14,1,1,30);break;
    case 'T': G(31,4,4,4,4,4,4);break;
    case 'U': G(17,17,17,17,17,17,14);break;
    case 'V': G(17,17,17,17,17,10,4);break;
    case 'W': G(17,17,17,21,21,21,10);break;
    case 'X': G(17,17,10,4,10,17,17);break;
    case 'Y': G(17,17,10,4,4,4,4);break;
    case 'Z': G(31,1,2,4,8,16,31);break;
    case '0': G(14,17,19,21,25,17,14);break;
    case '1': G(4,12,4,4,4,4,14);break;
    case '2': G(14,17,1,2,4,8,31);break;
    case '3': G(30,1,1,6,1,1,30);break;
    case '4': G(2,6,10,18,31,2,2);break;
    case '5': G(31,16,16,30,1,1,30);break;
    case '6': G(14,16,16,30,17,17,14);break;
    case '7': G(31,1,2,4,8,8,8);break;
    case '8': G(14,17,17,14,17,17,14);break;
    case '9': G(14,17,17,15,1,1,14);break;
    case ':': G(0,4,4,0,4,4,0);break;
    case '.': G(0,0,0,0,0,12,12);break;
    case '-': G(0,0,0,31,0,0,0);break;
    case '/': G(1,1,2,4,8,16,16);break;
    case '+': G(0,4,4,31,4,4,0);break;
    case '=': G(0,31,0,31,0,0,0);break;
    case '_': G(0,0,0,0,0,0,31);break;
    case '#': G(10,10,31,10,31,10,10);break;
    case '?': G(14,17,1,2,4,0,4);break;
    case '!': G(4,4,4,4,4,0,4);break;
    case '(': G(2,4,8,8,8,4,2);break;
    case ')': G(8,4,2,2,2,4,8);break;
    case '[': G(14,8,8,8,8,8,14);break;
    case ']': G(14,2,2,2,2,2,14);break;
    case ' ': break;
    default:G(31,17,2,4,4,0,4);break;
    }
}

static void paint(uint32_t x,uint32_t y,uint8_t r,uint8_t g,uint8_t b) {
    if(!hdmi.ready||x>=hdmi.w||y>=hdmi.h)return;
    volatile uint8_t *p=(volatile uint8_t *)hdmi.kva+
            (uintptr_t)y*hdmi.pitch+(uintptr_t)x*(hdmi.depth/8u);
    if(hdmi.order==1u){uint8_t t=r;r=b;b=t;}
    if(hdmi.depth==16u){
        const uint16_t v=(uint16_t)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));
        p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);
    } else {
        p[0]=b;p[1]=g;p[2]=r;p[3]=0u;
    }
}
static void stormaga_hdmi_text(uint32_t x,uint32_t y,const char *s){
    while(s && *s && x+12u<hdmi.w){
        uint8_t dots[7]={0};
        glyph(*s++,dots);
        for(unsigned row=0;row<7u;row++)
            for(unsigned col=0;col<5u;col++)
                if(dots[row]&(1u<<(4u-col)))
                    for(unsigned yy=0;yy<2u;yy++)
                        for(unsigned xx=0;xx<2u;xx++)
                            paint(x+col*2u+xx,y+row*2u+yy,246u,247u,255u);
        x+=12u;
    }
}
/* Compact information POST, held for at least 2 seconds while the
 * Amiga CPU starts. The guest video is never permanently overlaid. */
static void frf_post_rect_p29(uint32_t x,uint32_t y,
        uint32_t w,uint32_t h,uint8_t r,uint8_t g,uint8_t b){
    for(uint32_t yy=y;yy<y+h && yy<hdmi.h;yy++)
        for(uint32_t xx=x;xx<x+w && xx<hdmi.w;xx++)
            paint(xx,yy,r,g,b);
}
static void frf_post_repaint_p29(void){
    if(!hdmi.ready || !frf_post_visible_p29)return;
    const uint32_t left=hdmi.w>=820u?(hdmi.w-820u)/2u:0u;
    const uint32_t top=(hdmi.h-360u)/2u;
    frf_post_rect_p29(left,top,820u,360u,7u,15u,25u);
    frf_post_rect_p29(left,top,820u,5u,45u,170u,198u);
    frf_post_rect_p29(left+22u,top+58u,776u,1u,72u,106u,121u);
    stormaga_hdmi_text(left+30u,top+22u,"FUTURE RETRO FUSION");
    stormaga_hdmi_text(left+30u,top+72u,"EMU68AGA P65 - RASPBERRY PI 5");
    stormaga_hdmi_text(left+30u,top+106u,"NATIVE EMU68 JIT  +  STORMAGA");
    stormaga_hdmi_text(left+30u,top+138u,"HDMI WIDTH/HEIGHT (HEX)");
    char geom[9];frf_post_hex_p32(hdmi.w,geom);
    stormaga_hdmi_text(left+330u,top+138u,geom);
    frf_post_hex_p32(hdmi.h,geom);
    stormaga_hdmi_text(left+450u,top+138u,geom);
    stormaga_hdmi_text(left+30u,top+170u,"BOOT  CAFFEINEOS / AMIGA RDB");
    stormaga_hdmi_text(left+30u,top+199u,"USB  RP1 XHCI HOST / MOUSE / KEYBOARD");
    char post_hex[9];
    stormaga_hdmi_text(left+30u,top+221u,"CPU1");
    frf_post_hex_p32(frf_usb_rc_p32,post_hex);
    stormaga_hdmi_text(left+91u,top+221u,post_hex);
    stormaga_hdmi_text(left+240u,top+221u,"STAGE");
    frf_post_hex_p32(frf_usb_stage_p32,post_hex);
    stormaga_hdmi_text(left+314u,top+221u,post_hex);
    stormaga_hdmi_text(left+463u,top+221u,"ERR");
    frf_post_hex_p32(frf_usb_err_p32,post_hex);
    stormaga_hdmi_text(left+511u,top+221u,post_hex);
#ifdef FRF_PI5_P43_USB_DIAG
    stormaga_hdmi_text(left+645u,top+239u,
                 p43_usb.detected>=3u?"KEY REPORT RECEIVED":p43_usb.detected==2u?"KEY BOOT PROTOCOL":p43_usb.detected?"KEYBOARD DETECTED":"KEYBOARD NOT DETECTED");
#endif
    stormaga_hdmi_text(left+30u,top+320u,"KEYS");
    frf_post_hex_p32(p43_usb.accepted,post_hex);
    stormaga_hdmi_text(left+95u,top+320u,post_hex);
    stormaga_hdmi_text(left+240u,top+320u,"ACK");
    frf_post_hex_p32(p43_usb.acks,post_hex);
    stormaga_hdmi_text(left+290u,top+320u,post_hex);
    stormaga_hdmi_text(left+645u,top+221u,
                        frf_usb_ready_p32?"RING OK":"RING --");
    const uint32_t x=left+30u,y=top+257u;
    frf_post_rect_p29(x,y,760u,17u,25u,45u,60u);
    const uint32_t n=frf_post_stage_p29>8u?8u:frf_post_stage_p29;
    frf_post_rect_p29(x,y,760u*n/8u,17u,45u,181u,198u);
    stormaga_hdmi_text(left+30u,top+292u,
        frf_post_stage_p29>=8u?"CHIPSET SCHEDULER READY":
        frf_post_stage_p29>=7u?"CHIPSET CPU ONLINE":
        frf_post_stage_p29>=3u?"CHIP RAM AND AGA READY":
        "INITIALISING HARDWARE");
    /* A one-time RGB sanity check in the POST, not an ongoing diagnostic:
     * firmware mailbox 0=BGR, 1=RGB. Rectangles must appear R, G, B. */
    frf_post_rect_p29(left+554u,top+312u,52u,16u,238u,22u,22u);
    frf_post_rect_p29(left+618u,top+312u,52u,16u,20u,223u,44u);
    frf_post_rect_p29(left+682u,top+312u,52u,16u,26u,82u,241u);
    stormaga_hdmi_text(left+572u,top+331u,"R");
    stormaga_hdmi_text(left+636u,top+331u,"G");
    stormaga_hdmi_text(left+700u,top+331u,"B");
    arm_flush_cache(hdmi.kva,(uint32_t)((uint64_t)hdmi.pitch*hdmi.h));
}
void stormaga_hdmi_usb_p32(uint32_t psci_rc,unsigned stage,
                           unsigned error,unsigned ring_ready){
    if(frf_usb_rc_p32==psci_rc &&
       frf_usb_stage_p32==(stage&255u) &&
       frf_usb_err_p32==(error&255u) &&
       frf_usb_ready_p32==(ring_ready?1u:0u))return;
    frf_usb_rc_p32=psci_rc;
    frf_usb_stage_p32=stage&255u;
    frf_usb_err_p32=error&255u;
    frf_usb_ready_p32=ring_ready?1u:0u;
    if(hdmi.ready && frf_post_visible_p29 && !frf_post_complete_p29)
        frf_post_repaint_p29();
}
#ifdef FRF_PI5_P43_USB_DIAG
void stormaga_hdmi_usb_kbd_p43(unsigned rc,unsigned stage,unsigned error,
    unsigned active,unsigned detected,unsigned head,unsigned tail,
    unsigned accepted,unsigned acks,unsigned icr_reads,
    unsigned irq_events,unsigned last_raw,unsigned waiting) {
    const unsigned changed=(p43_usb.rc!=rc) ||
             (p43_usb.stage!=stage) || (p43_usb.err!=error) ||
             (p43_usb.ring_ready!=active) ||
             (p43_usb.detected!=detected)||(p43_usb.accepted!=accepted)||(p43_usb.acks!=acks);
    p43_usb.rc=rc;
    p43_usb.stage=stage;
    p43_usb.err=error;
    p43_usb.ring_ready=active;
    p43_usb.detected=detected;
    p43_usb.head=head;
    p43_usb.tail=tail;
    p43_usb.accepted=accepted;
    p43_usb.acks=acks;
    p43_usb.icr_reads=icr_reads;
    p43_usb.irq_events=irq_events;
    p43_usb.last_raw=last_raw;
    p43_usb.waiting=waiting;
    /* Repaint POST when physical USB enumeration changes during its hold.
     * Always use the native HDMI frame, independent of RTG/mailbox. */
    if(changed && hdmi.ready && frf_post_visible_p29 &&
       !frf_post_complete_p29) frf_post_repaint_p29();
}
#endif
void stormaga_hdmi_boot_marker(void) {
    if(!hdmi.ready)return;
    frf_post_start_p29=bcm2712_cntpct();
    frf_post_stage_p29=1u;
    frf_post_complete_p29=0u;
    frf_post_visible_p29=1u;
    frf_post_rect_p29(0u,0u,hdmi.w,hdmi.h,4u,11u,18u);
    frf_post_repaint_p29();
}
#ifdef FRF_PI5_P40_DIAG
/* Persistent after-Workbench-overlay diagnostic. Astra 6.2: distinguish
 * register sampling, decoder failure, guest source mapping and real
 * RTG pixels. Draw AFTER native/RTG framebuffer, always on visible HDMI. */
static void frf_p40_text_hex(unsigned x,unsigned y,
                            const char *label,uint32_t number){
    char buf[9];
    stormaga_hdmi_text(x,y,label);
    frf_post_hex_p32(number,buf);
    const unsigned count=(unsigned)__builtin_strlen(label);
    stormaga_hdmi_text(x+(count+1u)*12u,y,buf);
}
static void frf_p40_osd(void){
    if(!hdmi.ready || hdmi.h<160u)return;
#ifdef FRF_PI5_P44_RTG
    const unsigned top=hdmi.h-159u;
    frf_post_rect_p29(0u,top,hdmi.w,159u,2u,7u,13u);
#elif defined(FRF_PI5_P43_USB_DIAG)
    const unsigned top=hdmi.h-128u;
    frf_post_rect_p29(0u,top,hdmi.w,128u,2u,7u,13u);
#else
    const unsigned top=hdmi.h-87u;
    frf_post_rect_p29(0u,top,hdmi.w,87u,2u,7u,13u);
#endif
    frf_post_rect_p29(0u,top,hdmi.w,3u,58u,180u,205u);
    frf_p40_text_hex(11u,top+9u,"SEL",p40_diag.sel);
    frf_p40_text_hex(192u,top+9u,"CHG",p40_diag.change_count);
    frf_p40_text_hex(385u,top+9u,"VC4",p40_diag.c4);
    frf_p40_text_hex(579u,top+9u,"VC6",p40_diag.c6);
    frf_p40_text_hex(776u,top+9u,"HVS",p39_hvs_guest?frf_p36_readle32(p39_hvs_guest,0x58u):0u);
    frf_p40_text_hex(969u,top+9u,"ST",p40_diag.status);
#ifdef FRF_PI5_P44_RTG
    stormaga_hdmi_text(1130u,top+9u,"P65 RTG");
#elif defined(FRF_PI5_P43_USB_DIAG)
    stormaga_hdmi_text(1130u,top+9u,"P43 P96");
#else
    stormaga_hdmi_text(1130u,top+9u,"P40 P96");
#endif
    frf_p40_text_hex(11u,top+29u,"VM",p40_diag.vc4_mem_base);
    frf_p40_text_hex(172u,top+29u,"SZ",p40_diag.vc4_mem_size);
    frf_p40_text_hex(347u,top+29u,"SRC",p40_diag.source);
    frf_p40_text_hex(544u,top+29u,"PA",p40_diag.src_pa);
    frf_p40_text_hex(704u,top+29u,"ERR",p40_diag.src_reject);
    frf_p40_text_hex(911u,top+29u,"RTG",p40_diag.blits);
    frf_p40_text_hex(1091u,top+29u,"AGA",p40_diag.native_frames);
#ifdef FRF_PI5_P43_USB_DIAG
    frf_p40_text_hex(11u,top+51u,"USB",p43_usb.rc);
    frf_p40_text_hex(198u,top+51u,"UST",p43_usb.stage);
    frf_p40_text_hex(389u,top+51u,"UER",p43_usb.err);
    frf_p40_text_hex(572u,top+51u,"RDY",p43_usb.ring_ready);
    frf_p40_text_hex(758u,top+51u,"KBD",p43_usb.detected);
    frf_p40_text_hex(954u,top+51u,"HEAD",p43_usb.head);
    frf_p40_text_hex(1140u,top+51u,"T",p43_usb.tail);
    frf_p40_text_hex(11u,top+74u,"KEY",p43_usb.accepted);
    frf_p40_text_hex(198u,top+74u,"ACK",p43_usb.acks);
    frf_p40_text_hex(389u,top+74u,"ICR",p43_usb.icr_reads);
    frf_p40_text_hex(572u,top+74u,"IRQ",p43_usb.irq_events);
    frf_p40_text_hex(758u,top+74u,"RAW",p43_usb.last_raw);
    frf_p40_text_hex(954u,top+74u,"WAIT",p43_usb.waiting);
    stormaga_hdmi_text(11u,top+98u,
       "USB: CORE1 STAGE / PHYSICAL KEYBOARD / CIA SERIAL IRQ AND ACK");
    stormaga_hdmi_text(11u,top+114u,
       "RTG ST: 0 OFF  1 EMPTY  3 NO PLANE  5 VALID  6 FB MAP  7 BLIT OK");
#ifdef FRF_PI5_P44_RTG
    extern volatile uint32_t frf_p44_mail_tx,frf_p44_mail_rx;
    extern volatile uint32_t frf_p44_mail_error,frf_p44_mail_tag;
    extern volatile uint32_t frf_p44_mail_guest_ptr;
    frf_p40_text_hex(11u,top+137u,"MBTX",frf_p44_mail_tx);
    frf_p40_text_hex(250u,top+137u,"MBRX",frf_p44_mail_rx);
    frf_p40_text_hex(490u,top+137u,"MBERR",frf_p44_mail_error);
    frf_p40_text_hex(775u,top+137u,"TAG",frf_p44_mail_tag);
    frf_p40_text_hex(1025u,top+137u,"PTR",frf_p44_mail_guest_ptr);
#endif
#else
    stormaga_hdmi_text(11u,top+54u,
       "ST 0 OFF  1 EMPTY  2 OOB  3 NO PLANE  4 FORMAT  5 LIST OK");
    stormaga_hdmi_text(11u,top+72u,
       "6 FB MAP ERROR  7 RTG BLIT OK  8 RTG BLIT ERROR");
#endif
}
#endif

#ifdef FRF_PI5_PI4_RTG_BACKEND
/* CPU2-only. Each callback is invoked for a completed destination row
 * or cursor row, never for a partly converted output. */
static void p64_rtg_flush(uintptr_t addr,unsigned bytes) {
    arm_flush_cache(addr,bytes);
}
static uint32_t p64_slice_us_peak,p64_slice_over_budget,p64_slice_count;
static unsigned p64_last_source_w,p64_last_source_h;
void stormaga_hdmi_rtg_slice_p64(void){
    frf_p64_rtg_t *const task=p64_native.active?&p64_native:&p64_rtg;
    if(!task->active)return;
    const uint64_t t0=bcm2712_cntpct();
    const int rc=frf_p64_step(task);
    const uint64_t dt=bcm2712_cntpct()-t0;
    const uint64_t hz=bcm2712_cntfrq();
    const uint32_t us=(uint32_t)(dt>UINT64_MAX/1000000u?
           UINT32_MAX:(dt*1000000u)/hz);
    if(us>p64_slice_us_peak)p64_slice_us_peak=us;
    if(us>32u)++p64_slice_over_budget;
    ++p64_slice_count;
    if(rc==1&&task==&p64_native){
        /* Native WHDLoad frame committed; no RTG pixel writes can run
         * concurrently, and chipset scanline service continued. */
        ++hdmi.frame_count;
    }else if(rc==1) {
        /* First P96 frame is shown only when its entire content and
         * cursor are committed to the firmware single-page scanout. */
        p39_native_owns=0u;
        frf_p61_commit_rtg(&p61_owner);
        p64_last_source_w=p64_rtg.plane.src_w;
        p64_last_source_h=p64_rtg.plane.src_h;
        ++p39_rtg_rendered;
        if(!p39_rtg_logged){
            kprintf("[P64] FIRST P96 RTG FRAME ASYNC source %ux%u fmt=%u\n",
                   p64_rtg.plane.src_w,p64_rtg.plane.src_h,p64_rtg.plane.fmt);
            p39_rtg_logged=1u;
        }
        ++hdmi.frame_count;
#ifdef FRF_PI5_P40_DIAG
        p40_diag.status=FRF_P40_BLIT_OK;
        ++p40_diag.blits;
#endif
    }else if(rc<0)++p39_rtg_invalid;
}
unsigned stormaga_hdmi_rtg_pending_p64(void){
    return p64_rtg.active||p64_native.active;
}
void stormaga_hdmi_rtg_diag_p64(unsigned lines){
#ifdef FRF_PI5_P40_DIAG
    if(!hdmi.ready||!p61_owner.rtg_presented||
       frf_post_visible_p29)return;
    if(p61_owner.native_after_rtg){
        /* WHDLoad diagnostic while native games are active: CPU0 JIT
         * progress independent of CPU2 native frame completion. */
        extern volatile uint32_t frf_guest_pc_boundary_v21;
        extern volatile uint32_t frf_cpu_block_sample_seq_v21;
        extern volatile uint32_t frf_irq_entry_seq_v21;
        frf_post_rect_p29(0u,0u,hdmi.w,20u,2u,7u,13u);
        frf_p40_text_hex(4u,2u,"JPC",frf_guest_pc_boundary_v21);
        frf_p40_text_hex(174u,2u,"SEQ",frf_cpu_block_sample_seq_v21);
        frf_p40_text_hex(344u,2u,"IRQ",frf_irq_entry_seq_v21);
        frf_p40_text_hex(514u,2u,"LINE",lines);
        frf_p40_text_hex(684u,2u,"NFR",p64_native.committed_frames);
        arm_flush_cache(hdmi.kva,20u*hdmi.pitch);
        return;
    }
    const unsigned dy=hdmi.h-20u;
    frf_post_rect_p29(0u,dy,hdmi.w,20u,2u,7u,13u);
    frf_p40_text_hex(4u,dy+2u,"OUT",(hdmi.w<<16)|hdmi.h);
    frf_p40_text_hex(174u,dy+2u,"SRC",
                  (p64_last_source_w<<16)|p64_last_source_h);
    frf_p40_text_hex(344u,dy+2u,"KBD",p43_usb.detected);
    frf_p40_text_hex(514u,dy+2u,"KEY",p43_usb.accepted);
    frf_p40_text_hex(684u,dy+2u,"OWN",
                         (unsigned)(__atomic_load_n(
                           &p65_switch_word,__ATOMIC_ACQUIRE)&3u));
    extern volatile uint32_t frf_guest_pc_boundary_v21;
    extern volatile uint32_t frf_cpu_block_sample_seq_v21;
    extern volatile uint32_t frf_irq_entry_seq_v21;
    frf_p40_text_hex(854u,dy+2u,"JPC",frf_guest_pc_boundary_v21);
    frf_p40_text_hex(1024u,dy+2u,"SEQ",frf_cpu_block_sample_seq_v21);
    frf_p40_text_hex(1194u,dy+2u,"IRQ",frf_irq_entry_seq_v21);
    frf_p40_text_hex(1364u,dy+2u,"LINE",lines);
    frf_p40_text_hex(1534u,dy+2u,"PAINT",p64_rtg.committed_frames);
    const uint64_t cmd=__atomic_load_n(&p65_switch_word,__ATOMIC_ACQUIRE);
    frf_p40_text_hex(1704u,dy+2u,"SWQ",(unsigned)(cmd>>32u));
    arm_flush_cache(hdmi.kva+(uintptr_t)dy*hdmi.pitch,20u*hdmi.pitch);
#else
    (void)lines;
#endif
}
int stormaga_hdmi_present_p39(const uint32_t *aga,
    unsigned dmacon,unsigned bplcon,uint32_t vbr,uint64_t copper){
    if(!hdmi.ready||!aga)return -1;
    if(frf_post_visible_p29){
        const uint64_t now=bcm2712_cntpct();
        if(now-frf_post_start_p29<bcm2712_cntfrq()*7u)return 0;
        frf_post_visible_p29=0u;
        frf_post_complete_p29=1u;
        frf_post_rect_p29(0u,0u,hdmi.w,hdmi.h,0u,0u,0u);
    }
    frf_p36_plane_t plane={0};
    const int surface=p39_probe_real_rtg(&plane);
    const int picture=p39_native_picture(aga);
    /* Only actual native bitmap evidence authorizes abandoning RTG.
     * On cold boot with no prior P96 surface, native Kickstart is still
     * displayed normally. This changes no JIT, IRQ, disk or USB path. */
    const uint64_t switch_snapshot=__atomic_load_n(
                             &p65_switch_word,__ATOMIC_ACQUIRE);
    const unsigned sequence=(unsigned)(switch_snapshot>>32u);
    const unsigned requested=(unsigned)(switch_snapshot&3u);
    const int native=((dmacon&0x0300u)==0x0300u) &&
         (((bplcon&0x7000u)!=0u)||((bplcon&0x0010u)!=0u));
    int choose_native=1;
    if(surface){
        /* DMAEN + BPLEN and actual plane count, not blank DMA alone.
         * AGA fully remains fallback until P96 publishes a real plane. */
        /* Pi4's real HVS list is switched to our native LIST_A/B
         * during games. Pi5 firmware framebuffer has no such HVS list;
         * emulate that ownership witness while native holds the screen.
         * Otherwise a stale P96 display list would reclaim every frame.
         */
        const int own=p39_native_owns?1:0;
        const unsigned live=own?0xfffe0000u:plane.list_word;
        choose_native=frf_pi5_pi4_native_visible_p38(
             &p39_rtg_handoff,live,own,native,
             picture?200:0,picture,vbr,copper,picture,0,1);
        /* SetSwitch requests are INTENT, not proof that the new screen
         * has valid content. P96 -> native and native -> P96 commit only
         * when a valid source exists. */
        choose_native=(int)frf_p65_choose(&p65_switch,&p61_owner,
                           1u,picture,native,requested,sequence,
                           choose_native);
        if(!choose_native){
            /* P96 resume is authoritative. Stop any in-flight AGA
             * video task before touching the same physical framebuffer. */
            if(p64_native.active)frf_p64_cancel(&p64_native);
            const frf_p36_plane_t original=plane;
            plane.x=plane.y=0u;
            plane.w=hdmi.w;plane.h=hdmi.h;
            frf_pi5_p96_cursor_p39_t cursor={0};
            const frf_pi5_p96_cursor_p39_t *cp=NULL;
            if(frf_pi5_p96_cursor_decode_p39(p39_hvs_guest,&original,&cursor)){
                int64_t x=((int64_t)cursor.x-original.x)*hdmi.w/original.w;
                int64_t y=((int64_t)cursor.y-original.y)*hdmi.h/original.h;
                /* P62: location follows the scaled RTG desktop, but
                 * pointer glyph retains its native P96 pixel dimensions.
                 * Previously 1366x768->1920x1080 enlarged a 32px arrow
                 * into noninteger-spaced 45px pixels (fuzzy/frayed). */
                /* cursor.dst_w/h intentionally kept in physical pixels. */
                if(x>=0&&y>=0&&x<hdmi.w&&y<hdmi.h&&cursor.dst_w&&cursor.dst_h){
                    cursor.x=(unsigned)x;cursor.y=(unsigned)y;cp=&cursor;
                }
            }
            if(p64_rtg.active) {
                /* Coalesce guest P96 page/list swaps while one image is
                 * still drawing. Repeated cancellation at the 50Hz list
                 * boundary would prevent a 1920x1080 image EVER completing.
                 * The next completed scanout takes the latest guest
                 * descriptor. Only a switch to native or an absent real
                 * P96 surface cancels work immediately. */
                return 0;
            }
            if(frf_p64_begin(&p64_rtg,&plane,p39_hvs_guest,
                 p39_fetch_row,NULL,(volatile uint8_t*)(uintptr_t)hdmi.kva,
                 hdmi.depth/8u,hdmi.size,hdmi.w,hdmi.h,
                 hdmi.pitch,hdmi.order,cp,p64_rtg_flush)){
                /* No expensive pixel conversion or hash on the frame
                 * deadline. CPU2 uses its spare inter-scanline budget.
                 * P96 is officially committed only after full-frame
                 * cursor+cache completion from the CPU2 slice worker. */
                return 0;
            }
            ++p39_rtg_invalid;
            /* If a previously working P96 surface cannot be converted,
             * do not overwrite its last correct scanout with native. */
            if(p61_owner.rtg_presented)return 0;
#ifdef FRF_PI5_P40_DIAG
            p40_diag.status=FRF_P40_BLIT_FAILED;
#endif
            /* Renderer failed: NEVER display black or corrupt HDMI.
             * Continue native P33 output rather than declaring success. */
        }
        if(choose_native && !p39_native_owns &&
           p39_rtg_handoff.h.takeovers>0u){
            ++p39_rtg_claims;
            if(p39_rtg_claims==1u)
                kprintf("[P39 RTG] Native AGA/ W H D takeover\n");
        }
    }
    if(!surface){
        /* P96 descriptor vanished. Do not continue writing a stale
         * P96 in-flight render across native-game mode transition. */
        if(p64_rtg.active)frf_p64_cancel(&p64_rtg);
        choose_native=(int)frf_p65_choose(&p65_switch,&p61_owner,
                           0u,picture,native,requested,sequence,1u);
        if(!choose_native){
            /* Keep the last valid P96 pixels while its display list is
             * absent. Do not clear, recolour or flush the scanout here.
             * The next real P96 frame forces redraw after native use. */
            ++hdmi.frame_count;
            return 0;
        }
    }
    /* CRITICAL: native fallback BEFORE Picasso96 appears must NOT become
     * a fabricated native HVS owner. Otherwise when P96 first publishes
     * its real list we conceal it behind the fake own-list forever.
     * Native ownership is only latched AFTER a proven P96 takeover and
     * a Pi4 handoff transition back to native AGA. */
    frf_p64_cancel(&p64_rtg); /* native is the only CPU2 scanout writer */
    p39_native_owns=frf_pi5_p39_native_latch(surface,
                                   choose_native,&p39_rtg_handoff);
    if(p61_owner.rtg_presented) {
        if(!p64_native.active) {
            const frf_p36_plane_t frame={
              .layout=4u,.fmt=7u,.pixel_order=0u,.bpp=4u,
              .src_w=800u,.src_h=286u,.pitch=3200u,
              .x=0u,.y=0u,.w=hdmi.w,.h=hdmi.h,
              .source_guest=P64_NATIVE_SOURCE
            };
            if(frf_p64_begin(&p64_native,&frame,p64_native_shadow,
                p64_native_fetch,(void*)(uintptr_t)aga,
                (volatile uint8_t*)(uintptr_t)hdmi.kva,
                hdmi.depth/8u,hdmi.size,hdmi.w,hdmi.h,
                hdmi.pitch,hdmi.order,NULL,p64_rtg_flush)){
                if((picture&&native) ||
                   frf_p65_native_explicit(&p65_switch))
                   frf_p61_commit_native(&p61_owner);
                return 0;
            }
        }else return 0; /* coalesce native frames, never block CPU2 */
    }
    /* Cold-boot native Kickstart uses its unchanged P62 renderer.
     * WHDLoad native from RTG uses the bounded compositor above. */
    const int ok=stormaga_pi5_video_blit((volatile void*)hdmi.kva,
            hdmi.size,hdmi.pitch,hdmi.w,hdmi.h,
            hdmi.depth,hdmi.order,aga);
    if(ok)return ok;
    if((picture&&native) || frf_p65_native_explicit(&p65_switch))
        frf_p61_commit_native(&p61_owner);
#ifdef FRF_PI5_P40_DIAG
    ++p40_diag.native_frames;
    frf_p40_osd();
    /* Native-game state: blank output can be caused by a stalled game,
     * disabled DMA, or a rendering fault. Do not guess between them. */
    frf_post_rect_p29(0u,0u,hdmi.w,40u,2u,7u,13u);
    frf_p40_text_hex(4u,2u,"DMA",dmacon);
    frf_p40_text_hex(180u,2u,"BPL",bplcon);
    frf_p40_text_hex(356u,2u,"ENA",p53_ena);
    frf_p40_text_hex(532u,2u,"REQ",p53_req);
    frf_p40_text_hex(708u,2u,"OWN",requested);
    frf_p40_text_hex(4u,21u,"VBR",vbr);
    frf_p40_text_hex(180u,21u,"COP",(uint32_t)copper);
    frf_p40_text_hex(356u,21u,"PIC",p39_native_picture(aga));
    frf_p40_text_hex(532u,21u,"SWQ",sequence);
    frf_p40_text_hex(708u,21u,"NRQ",p65_switch.native_requests);
    frf_p40_text_hex(884u,21u,"RRQ",p65_switch.rtg_requests);
#endif
    arm_flush_cache(hdmi.kva,
         (uint32_t)((uint64_t)hdmi.pitch*hdmi.h));
    ++hdmi.frame_count;
    return 0;
}
#endif
int stormaga_hdmi_present(const uint32_t *aga){
    if(!hdmi.ready||!aga)return -1;
    if(frf_post_visible_p29){
        const uint64_t now=bcm2712_cntpct();
        const uint64_t hold=bcm2712_cntfrq()*7u;
        if(now-frf_post_start_p29<hold)return 0;
        /* One clean transition. No stale text, colored diagnostics,
         * stage boxes or bars may survive under/around guest video. */
        frf_post_visible_p29=0u;
        frf_post_complete_p29=1u;
        frf_post_rect_p29(0u,0u,hdmi.w,hdmi.h,0u,0u,0u);
    }
    const int ok=stormaga_pi5_video_blit((volatile void*)hdmi.kva,
            hdmi.size,hdmi.pitch,hdmi.w,hdmi.h,
            hdmi.depth,hdmi.order,aga);
    if(ok)return ok;
    arm_flush_cache(hdmi.kva,(uint32_t)((uint64_t)hdmi.pitch*hdmi.h));
    hdmi.frame_count++;
    return 0;
}
void stormaga_hdmi_progress(unsigned stage){
    if(!hdmi.ready||!frf_post_visible_p29||frf_post_complete_p29)return;
    if(stage>8u)stage=8u;
    if(stage>frf_post_stage_p29){
        frf_post_stage_p29=stage;
        frf_post_repaint_p29();
    }
}

static void hex8(uint32_t v,char out[9]);
/* P21 source-diagnostic HUD: host-clocked on CPU2 independently of AGA frame
 * completion; guest PC is sampled at actual Emu68 JIT unit boundaries.
 * The diagnostic overlay intentionally covers a small top slice of guest
 * video so it remains visible even when Kickstart displays only grey. */
void stormaga_hdmi_diag_v21(uint32_t heartbeat,uint32_t pc_at_jit,
    uint32_t block_seq,uint32_t irq_entries,uint32_t irq_level,
    uint32_t frames,uint32_t lines,uint32_t ovl,uint32_t zorro,
    uint32_t custom_writes,uint32_t presented_ipl){
    if(!frf_diag_enabled_p29)return; /* clean production screen */
    /* Store latest full host/guest snapshot for redraw after every AGA
     * presentation. This does not sample any guest register on CPU2. */
    diag_latched_v21[0]=heartbeat;diag_latched_v21[1]=pc_at_jit;
    diag_latched_v21[2]=block_seq;diag_latched_v21[3]=irq_entries;
    diag_latched_v21[4]=irq_level;diag_latched_v21[5]=frames;
    diag_latched_v21[6]=lines;diag_latched_v21[7]=ovl;
    diag_latched_v21[8]=zorro;diag_latched_v21[9]=custom_writes;
    diag_latched_v21[10]=presented_ipl;
    diag_valid_v21=1u;
    if(!hdmi.ready)return;
    const uint32_t top=103u;
    for(uint32_t y=top;y<top+42u && y<hdmi.h;y++)
        for(uint32_t x=0u;x<hdmi.w;x++)
            paint(x,y,16u,31u,66u);
    char hex[9];
#define FIELD21(x,y,name,value) do { \
    stormaga_hdmi_text((x),(y),(name)); \
    hex8((uint32_t)(value),hex); \
    stormaga_hdmi_text((x)+12u*((uint32_t)sizeof(name)-1u)+8u,(y),hex); \
} while(0)
    FIELD21(16u,107u,"HB",heartbeat);
    FIELD21(216u,107u,"PCJ",pc_at_jit);
    FIELD21(450u,107u,"SEQ",block_seq);
    FIELD21(687u,107u,"IRQ",irq_entries);
    FIELD21(925u,107u,"FR",frames);
    FIELD21(16u,126u,"OV",ovl);
    FIELD21(216u,126u,"LV",irq_level);
    /* P23: number of stale mirror-high interrupt observations from CPU0. */
    FIELD21(450u,126u,"SH",presented_ipl);
    FIELD21(687u,126u,"ZI",zorro);
    FIELD21(925u,126u,"CW",custom_writes);
#undef FIELD21
    (void)lines;
    arm_flush_cache(hdmi.kva+(uintptr_t)top*hdmi.pitch,
                    (top+42u<=hdmi.h?42u:hdmi.h-top)*hdmi.pitch);
}

/* P22 host-timed, IRQ-source/Acknowledge dashboard.  No 68k-side MMIO
 * reads, no extra IRQ state changes, no native JIT translator changes. */
void stormaga_hdmi_irqdiag_v22(uint32_t enabled,uint32_t requested,
    uint32_t level3,uint32_t level2,uint32_t level6,
    uint32_t ack,uint32_t ack_val,uint32_t before,uint32_t after,
    uint32_t irq_per_frame){
    if(!frf_diag_enabled_p29)return; /* clean production screen */
    diag_latched_v22[0]=enabled;diag_latched_v22[1]=requested;
    diag_latched_v22[2]=level3;diag_latched_v22[3]=level2;
    diag_latched_v22[4]=level6;diag_latched_v22[5]=ack;
    diag_latched_v22[6]=ack_val;diag_latched_v22[7]=before;
    diag_latched_v22[8]=after;diag_latched_v22[9]=irq_per_frame;
    diag_valid_v22=1u;
    if(!hdmi.ready)return;
    const uint32_t top=151u;
    for(uint32_t y=top;y<top+44u && y<hdmi.h;y++)
        for(uint32_t x=0u;x<hdmi.w;x++)
            paint(x,y,13u,35u,59u);
    char h[9];
#define F22(X,Y,S,V) do { \
    stormaga_hdmi_text((X),(Y),(S)); \
    hex8((uint32_t)(V),h); \
    stormaga_hdmi_text((X)+12u*((uint32_t)sizeof(S)-1u)+6u,(Y),h); \
}while(0)
    F22(16u,154u,"EN",enabled);
    F22(265u,154u,"RQ",requested);
    F22(505u,154u,"L3",level3);
    F22(754u,154u,"L2",level2);
    F22(995u,154u,"L6",level6);
    F22(16u,175u,"AK",ack);
    F22(265u,175u,"AV",ack_val);
    F22(505u,175u,"BE",before);
    F22(754u,175u,"AF",after);
    F22(995u,175u,"IF",irq_per_frame);
#undef F22
    arm_flush_cache(hdmi.kva+top*hdmi.pitch,44u*hdmi.pitch);
}

/* P25: first actual $800000 guest dispatch and low Chip page alias.
 * HUD-only; source values originate from guest CPU and MMU page-table walk.
 * Drawing is once per host 500ms tick; no guest-MMIO reads here. */
void stormaga_hdmi_guestedge_p25(
    uint32_t seq,uint32_t from,uint32_t to,uint32_t rom_exits,
    uint32_t ex_n,uint32_t ex_vec,uint32_t ex_target,
    uint32_t guest_pa0,uint32_t chip_pa0) {
    if(!frf_diag_enabled_p29)return; /* clean production screen */
    diag_latched_p25[0]=seq; diag_latched_p25[1]=from;
    diag_latched_p25[2]=to; diag_latched_p25[3]=rom_exits;
    diag_latched_p25[4]=ex_n; diag_latched_p25[5]=ex_vec;
    diag_latched_p25[6]=ex_target;
    diag_latched_p25[7]=guest_pa0; diag_latched_p25[8]=chip_pa0;
    diag_valid_p25=1u;
    if(!hdmi.ready)return;
    const uint32_t top=201u;
    for(uint32_t y=top;y<top+44u && y<hdmi.h;y++)
        for(uint32_t x=0u;x<hdmi.w;x++)
            paint(x,y,34u,19u,49u);
    char h[9];
#define P25(X,Y,S,V) do { \
    stormaga_hdmi_text((X),(Y),(S)); \
    hex8((uint32_t)(V),h); \
    stormaga_hdmi_text((X)+12u*((uint32_t)sizeof(S)-1u)+6u,(Y),h); \
} while(0)
    P25(14u,203u,"ED",seq);
    P25(260u,203u,"FROM",from);
    P25(565u,203u,"TO",to);
    P25(915u,203u,"XR",rom_exits);
    P25(14u,224u,"XC",ex_n);
    P25(260u,224u,"XV",ex_vec);
    P25(565u,224u,"XT",ex_target);
    P25(915u,224u,"M0",guest_pa0);
    /* compare map0 with mapped chipset physical; MT 1=match */
    P25(1095u,224u,"MT",guest_pa0==chip_pa0?1u:0u);
#undef P25
    arm_flush_cache(hdmi.kva+(uintptr_t)top*hdmi.pitch,44u*hdmi.pitch);
}

/* P26: Copper true fetch instrumentation, not just COP1LC register. */
void stormaga_hdmi_copper_v26(const uint32_t *v) {
    if(!frf_diag_enabled_p29)return; /* clean production screen */
    if(!v)return;
    for(unsigned q=0;q<20;q++)diag_latched_p26[q]=v[q];
    diag_valid_p26=1u;
    if(!hdmi.ready)return;
    const uint32_t top=251u;
    for(uint32_t y=top;y<top+101u && y<hdmi.h;y++)
        for(uint32_t x=0u;x<hdmi.w;x++)
            paint(x,y,22u,45u,48u);
    char h[9];
#define P26(X,Y,S,V) do { \
    stormaga_hdmi_text((X),(Y),(S)); \
    hex8((uint32_t)(V),h); \
    stormaga_hdmi_text((X)+12u*((uint32_t)sizeof(S)-1u)+6u,(Y),h); \
} while(0)
    P26(14u,255u,"CR",v[0]);
    P26(265u,255u,"RR",v[1]);
    P26(510u,255u,"CP",v[2]);
    P26(770u,255u,"CS",v[3]);
    P26(1020u,255u,"RL",v[5]);
    P26(14u,274u,"CI",v[4]);
    P26(265u,274u,"FA",v[6]);
    P26(510u,274u,"FI",v[7]);
    P26(770u,274u,"LA",v[8]);
    P26(1020u,274u,"BC",v[9]);
    P26(14u,293u,"C1",v[10]);
    P26(265u,293u,"WT",v[11]);
    P26(14u,312u,"P0",v[12]);
    P26(265u,312u,"P1",v[13]);
    P26(510u,312u,"P2",v[14]);
    P26(770u,312u,"P3",v[15]);
    P26(14u,332u,"P4",v[16]);
    P26(265u,332u,"P5",v[17]);
    P26(510u,332u,"P6",v[18]);
    P26(770u,332u,"P7",v[19]);
#undef P26
    arm_flush_cache(hdmi.kva+(uintptr_t)top*hdmi.pitch,
                    (top+101u<=hdmi.h?101u:hdmi.h-top)*hdmi.pitch);
}

/* Debug display is strictly in the upper 72 lines, outside the
 * centered 800x286 AGA picture whose first row is 74 at 720p.
 * This exposes guest/secondary-CPU progress without modifying JIT. */
static void hex8(uint32_t v,char out[9]){
    const char hexd[]="0123456789ABCDEF";
    for(int i=7;i>=0;i--){out[i]=hexd[v&15u];v>>=4;}
    out[8]=0;
}
void stormaga_hdmi_live(uint32_t guest_pc,uint32_t frames,
                       uint32_t lines,unsigned flags){
    if(!frf_diag_enabled_p29)return; /* clean production screen */
    if(!hdmi.ready)return;
    for(unsigned y=49u;y<70u && y<hdmi.h;y++)
        for(unsigned x=12u;x<550u && x<hdmi.w;x++)
            paint(x,y,9u,26u,74u);
    char value[9];
    stormaga_hdmi_text(20u,52u,"PC");
    hex8(guest_pc,value);stormaga_hdmi_text(55u,52u,value);
    stormaga_hdmi_text(171u,52u,"FR");
    hex8(frames,value);stormaga_hdmi_text(205u,52u,value);
    stormaga_hdmi_text(320u,52u,"LN");
    hex8(lines,value);stormaga_hdmi_text(353u,52u,value);
    stormaga_hdmi_text(470u,52u,"S");
    hex8(flags,value);stormaga_hdmi_text(490u,52u,value);
    arm_flush_cache(hdmi.kva+49u*hdmi.pitch,21u*hdmi.pitch);
}
/* Extra M3.6 fields are explicitly a snapshot of upstream Emu68
 * state, not a claim that ctx.PC is the live native register between
 * JIT spill points. Text remains inside header y=49..70. */
void stormaga_hdmi_telemetry(uint32_t insn,uint32_t delta,
                            uint32_t ipl,uint32_t intena,
                            uint32_t intreq,uint32_t writes){
    if(!frf_diag_enabled_p29)return; /* clean production screen */
    if(!hdmi.ready)return;
    for(uint32_t y=49u;y<70u && y<hdmi.h;y++)
        for(uint32_t x=592u;x<hdmi.w;x++)
            paint(x,y,9u,26u,74u);
    char h[9];
    stormaga_hdmi_text(602u,52u,"I");
    hex8(insn,h);stormaga_hdmi_text(620u,52u,h);
    stormaga_hdmi_text(736u,52u,"D");
    hex8(delta,h);stormaga_hdmi_text(754u,52u,h);
    stormaga_hdmi_text(865u,52u,"IP");
    hex8(ipl,h);stormaga_hdmi_text(896u,52u,h);
    stormaga_hdmi_text(1000u,52u,"RQ");
    hex8(intreq,h);stormaga_hdmi_text(1032u,52u,h);
    stormaga_hdmi_text(1140u,52u,"W");
    hex8(writes,h);stormaga_hdmi_text(1156u,52u,h);
    /* INTENA goes to UART with the other IRQ status to keep the
     * single visible line readable at 1280 pixels. */
    (void)intena;
    arm_flush_cache(hdmi.kva+49u*hdmi.pitch,21u*hdmi.pitch);
}
/* M37: direct snapshot of ORIGINAL AGA core register state, entirely
 * outside the 800x286->1280x720 active picture. Lower border (y>=648).
 * This lets a black/grey Kickstart screen be attributed to DMA/copper,
 * not wrongly to Emu68 JIT or firmware display.
 */
void stormaga_hdmi_chipstate(uint32_t ena,uint32_t dma,uint32_t bpl,
                            uint32_t cop,uint32_t lines,uint32_t data,
                            uint32_t native,uint32_t last_addr,
                            uint32_t last_val,uint32_t writes,
                            uint32_t blits,uint32_t irq){
    if(!frf_diag_enabled_p29)return; /* clean production screen */
    if(!hdmi.ready)return;
    const uint32_t top=hdmi.h>700u?648u:hdmi.h>88u?hdmi.h-80u:0u;
    for(uint32_t y=top;y<hdmi.h;y++)
        for(uint32_t x=0u;x<hdmi.w;x++)
            paint(x,y,15u,24u,53u);
    char h[9];
#define OUT(X,Y,NAME,VAL) do { \
    stormaga_hdmi_text((X),(Y),(NAME)); \
    hex8((uint32_t)(VAL),h); \
    stormaga_hdmi_text((X)+((uint32_t)(sizeof(NAME)-1u)*12u)+5u,(Y),h); \
}while(0)
    OUT(20u,top+9u,"EN",ena);
    OUT(210u,top+9u,"DM",dma);
    OUT(400u,top+9u,"BP",bpl);
    OUT(590u,top+9u,"C1",cop);
    OUT(780u,top+9u,"VL",lines);
    OUT(970u,top+9u,"DT",data);
    OUT(20u,top+32u,"LW",last_addr);
    OUT(210u,top+32u,"LV",last_val);
    OUT(400u,top+32u,"CW",writes);
    OUT(590u,top+32u,"BL",blits);
    OUT(780u,top+32u,"IR",irq);
    OUT(970u,top+32u,"NV",native);
#undef OUT
    arm_flush_cache(hdmi.kva+(uintptr_t)top*hdmi.pitch,
                    (hdmi.h-top)*hdmi.pitch);
}
/* M38: readonly Zorro AutoConfig and non-IRQ write progress.
 * Shown on the third bottom-border row, outside the virtual Amiga
 * image and entirely independent of the Emu68 JIT registers. */
void stormaga_hdmi_autoconfig(uint32_t board_index,uint32_t z3_base,
                              uint32_t z3_size,uint32_t nonirq_count,
                              uint32_t nonirq_addr,uint32_t nonirq_value){
    if(!frf_diag_enabled_p29)return; /* clean production screen */
    if(!hdmi.ready)return;
    const uint32_t top=hdmi.h>700u?648u:hdmi.h>88u?hdmi.h-80u:0u;
    const uint32_t y=top+55u;
    if(y+15u>=hdmi.h)return;
    for(uint32_t yy=y;yy<y+17u && yy<hdmi.h;yy++)
        for(uint32_t x=0u;x<hdmi.w;x++)
            paint(x,yy,15u,24u,53u);
    char h[9];
#define SHOW(X,T,V) do { \
    stormaga_hdmi_text((X),y,(T)); \
    hex8((uint32_t)(V),h); \
    stormaga_hdmi_text((X)+((uint32_t)(sizeof(T)-1u)*12u)+5u,y,h); \
}while(0)
    SHOW(20u,"ZI",board_index);
    SHOW(210u,"Z3",z3_base);
    SHOW(400u,"ZS",z3_size);
    SHOW(590u,"NW",nonirq_count);
    SHOW(780u,"NA",nonirq_addr);
    SHOW(970u,"NE",nonirq_value);
#undef SHOW
    arm_flush_cache(hdmi.kva+(uintptr_t)y*hdmi.pitch,
                    (hdmi.h-y)*hdmi.pitch);
}
uint32_t stormaga_hdmi_ready(void){return hdmi.ready;}
