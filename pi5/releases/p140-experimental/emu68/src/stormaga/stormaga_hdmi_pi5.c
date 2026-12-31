/* SPDX-License-Identifier: MPL-2.0
 * BCM2712 firmware-allocated HDMI framebuffer for upstream Emu68 StormAGA.
 * Reuses exact Pi5 mailbox protocol and validated scanout geometry from
 * the earlier hardware-displayed diagnostic firmware.
 * Only the renderer writes pixels; no HVS or RP1 PIO register pokes.
 */
#include "stormaga_menu_pi5.h"
#include <stdint.h>
#include <stddef.h>
#include "support.h"
#include "devicetree.h"
#include "mmu.h"
#include "bcm2712_rp1.h"
#include "stormaga_pi5_video_blit.h"
#include "stormaga_hdmi_pi5.h"
#include "stormaga_post_pi5.h"
#include "stormaga_usb_worker_p31.h"
#include "pi5_hid_pad_guest_p89.h"
#ifdef FRF_PI5_PI4_RTG_BACKEND
#include "frf_pi5_pi4_rtg_adapter_p38.h"
#include "frf_pi5_p61_display_owner.h"
#include "frf_pi5_p65_display_owner.h"
#include "frf_pi5_p66_native_probe.h"
#include "frf_pi5_vc4shadow_p36.h"
#include "frf_pi5_p96_cursor_p39.h"
#include "frf_pi5_p51_dirty.h"
#include "frf_pi5_p64_rtg_async.h"
#include "frf_pi5_p68_cursor.h"
#include "frf_pi5_p69_present.h"
#include "frf_pi5_p69_capture.h"
#include "frf_pi5_p73_dirty.h"
#include "frf_p75_bcm2712_hvs.h"
#include "frf_p75_hvs6_plane.h"
#include "tlsf.h"
#include "frf_pi5_hvs_clock_p45.h"
#ifdef FRF_PI5_P40_DIAG
#include "frf_pi5_p40_p96_diag.h"
#endif
#endif

/* P70 quiet-video A/B: no RTG/native diagnostic painting into
 * scanout, but preserve all HDMI presentation, dcache maintenance,
 * chipset scanlines, and Pi3/Pi4-compatible video handoff. */
#define FRF_PI5_P70_QUIET_VIDEO 1
#define MBFULL UINT32_C(0x80000000)
#define MBEMPTY UINT32_C(0x40000000)
#define MBOK UINT32_C(0x80000000)
#define MB_CH 8u
#define MAX_PITCH 16384u
/* Upstream BCM2712 start.c explicitly RESERVES 0x3D000000..0x3FFFFFFF
 * for Pi5 VC firmware. M3.1 incorrectly excluded the entire video range.
 * Leave 0x3D000000..0x3D1FFFFF alone: telemetry, RP1 DMA, mailbox.
 * Firmware-authorised framebuffers from 0x3D200000..0x3FFFFFFF
 * are separate from 68k Fast RAM and eligible for mapping. */
#define PA_LIMIT UINT64_C(0x40000000)
#define VC_RESERVED_START UINT32_C(0x3d000000)
#define VC_SCRATCH_END UINT32_C(0x3d200000)
#define FB_SIZE_LIMIT UINT32_C(0x02800000)
typedef struct {
 uint32_t phys,size,w,h,pitch,depth,order;
 uintptr_t kva;
 uint32_t ready,frame_count;
} storm_hdmi_t;
static storm_hdmi_t hdmi;
/* P84 telemetry-only framebuffer dimensions (NOT HDMI mode timing).
 * Keep firmware-owned HVS and all native/RTG lists unchanged. */
uint32_t stormaga_hdmi_p84_canvas_wh(void) {
    return hdmi.ready ? ((hdmi.w&65535u)<<16)|(hdmi.h&65535u) : 0u;
}

static volatile unsigned p81_osd_visible,p81_osd_generation;
static unsigned p81_osd_painted_generation;
void stormaga_hdmi_osd_toggle_p81(void) {
    __atomic_xor_fetch(&p81_osd_visible,1u,__ATOMIC_ACQ_REL);
    __atomic_add_fetch(&p81_osd_generation,1u,__ATOMIC_RELEASE);
    __asm__ volatile("sev":::"memory");
}
static void p81_osd_composite(void);
static void frf_post_rect_p29(uint32_t,uint32_t,uint32_t,uint32_t,
                              uint8_t,uint8_t,uint8_t);


#ifdef FRF_PI5_PI4_RTG_BACKEND
/* Guest writes the old Pi4 VideoCore.card's memory-mapped register file.
 * CPU2 uses THE SAME TTBR0 uncached mapping, NOT a guessed kernel VA.
 * Declared ready only after final post-relocation page verification. */
static volatile uint8_t *p39_hvs_guest;
static frf_pi5_pi4_rtg_adapter_p38_t p39_rtg_handoff;
static unsigned p39_native_owns;
static frf_p64_rtg_t p64_rtg;
static uint8_t *p68_clean;
static unsigned p68_clean_bytes,p68_clean_valid;
static frf_p68_cursor_state_t p68_cursor;
void stormaga_hdmi_prepare_p68(void){
    /* CPU0 allocation before the chipset scheduler starts. The clean
     * surface is kernel-owned RAM, not a second firmware scanout page. */
    if(p68_clean||!hdmi.ready)return;
    const uint64_t n=(uint64_t)hdmi.pitch*hdmi.h;
    if(!n||n>UINT64_C(0x1000000))return;
    p68_clean=tlsf_malloc_aligned(tlsf,(uintptr_t)n,64u);
    if(p68_clean){
        p68_clean_bytes=(unsigned)n;
        kprintf("[P68] Cursor-free RTG shadow: %u bytes\n",p68_clean_bytes);
    }
}
static void p68_invalidate(void){
    p68_clean_valid=0u;
    frf_p68_reset(&p68_cursor);
}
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
    extern unsigned p67_native_trace;
    extern uint64_t p67_poll_last,p67_poll_prev;
    extern uint32_t p67_poll_count,p67_poll_changes;
    if(owner==1u){
        __atomic_store_n(&p67_poll_last,0u,__ATOMIC_RELAXED);
        __atomic_store_n(&p67_poll_prev,0u,__ATOMIC_RELAXED);
        __atomic_store_n(&p67_poll_count,0u,__ATOMIC_RELAXED);
        __atomic_store_n(&p67_poll_changes,0u,__ATOMIC_RELAXED);
    }
    /* Disable CPU0 native-only JIT instruction/ MMIO flight recording.
     * It was not part of a display or guest compatibility requirement. */
    __atomic_store_n(&p67_native_trace,0u,__ATOMIC_RELEASE);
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
       (pa<UINT64_C(0x3d200000) &&
        last>=UINT64_C(0x3d000000)) ||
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
    /* P68: validate endpoints here; the bounded phase-1 scan validates
     * every row before any pixel is painted, and each subsequent fetch
     * revalidates its range. Do not repeat a full 768-row MMU walk on
     * every 50 Hz frame while a prior job is still active. */
    if(!p39_fetch_row(NULL,plane->source_guest,bytes) ||
       !p39_fetch_row(NULL,(uint64_t)plane->source_guest+
                          (uint64_t)(plane->src_h-1u)*plane->pitch,bytes)){
#ifdef FRF_PI5_P40_DIAG
        p40_diag.status=FRF_P40_BAD_FB_MAP;
#endif
        return 0;
    }
    return 1;
}
/* P69: dedicated CPU3 unified HDMI presenter. All source captures, format
 * conversion, cursor compositing and FINAL HDMI pixel writes are performed
 * here after the first successful RTG takeover. Native Kickstart remains
 * on the proven CPU2 boot path until that handoff. CPU2's 15600 Hz scanline
 * scheduler only publishes lightweight nonblocking mailbox metadata. */
typedef struct {
 unsigned mode; /* 1=native 2=P96 */
 frf_p36_plane_t plane; /* original decoded P96 surface, not output geometry */
 const uint32_t *aga;
} frf_p69_message_t;
static frf_p69_message_t p69_msg;
static volatile uint32_t p69_msg_lock,p69_msg_seq,p69_request_mode;
static volatile uint32_t p69_worker_online,p69_buffers_ready,p69_owned;
static volatile uint32_t p69_rtg_presented,p69_native_presented;
static volatile uint32_t p69_mail_dropped,p69_unstable_dropped,p69_invalid_dropped;
static volatile uint32_t p69_copy_us,p69_convert_us,p69_present_us;
static uint8_t *p69_snapshot,*p69_staged;
static unsigned p69_staged_bytes;
/* P73 background is always cursor-free. CPU3 restores/paints only the
 * cursor rectangles and updates *only* changed background rows. */
static frf_p73_dirty_t p73_dirty;
static frf_p68_pointer_t p73_painted;
static volatile uint32_t p73_cursor_updates,p73_dirty_hdmi_rows;
static volatile uint32_t p73_max_present_us;
/* P71 hardware path witness, not a continuous debug logger. Paint exactly
 * one 12x12 square in the very top-right of a completed *RTG* frame:
 *   GREEN = CPU3 private-full-frame presenter; RED = CPU2 sliced fallback.
 * This makes actual output ownership visible to a phone photo, independent
 * of boot messages, logging, and guest frame-rate assumptions. */
static void p71_rtg_route_mark(unsigned core){
    if(!hdmi.ready || hdmi.w<16u || hdmi.h<16u ||
       (hdmi.depth!=16u&&hdmi.depth!=32u))return;
    const unsigned bpp=hdmi.depth/8u;
    const uint8_t r=core==3u?24u:225u;
    const uint8_t g=core==3u?225u:35u;
    const uint8_t b=core==3u?70u:20u;
    volatile uint8_t *fb=(volatile uint8_t*)(uintptr_t)hdmi.kva;
    /* Left BLUE shows worker reached CPU3 entry; middle YELLOW shows
     * that the entire private RTG pool was successfully allocated;
     * right RED/GREEN shows the actual framebuffer writer. A missing
     * blue/yellow mark is black, not a misleading "success" state. */
    const unsigned y0=4u;
    for(unsigned cell=0;cell<3u;cell++){
    const unsigned x0=hdmi.w-52u+cell*18u;
    const unsigned online=__atomic_load_n(&p69_worker_online,__ATOMIC_ACQUIRE);
    const unsigned ready=__atomic_load_n(&p69_buffers_ready,__ATOMIC_ACQUIRE);
    const uint8_t rr=cell==0?0u:(cell==1?(ready?245u:0u):r);
    const uint8_t gg=cell==0?0u:(cell==1?(ready?218u:0u):g);
    const uint8_t bb=cell==0?(online?225u:0u):(cell==1?0u:b);
    for(unsigned y=0;y<12u;y++){
        volatile uint8_t *row=fb+(uintptr_t)(y0+y)*hdmi.pitch+
                                 (uintptr_t)x0*bpp;
        for(unsigned x=0;x<12u;x++){
            const unsigned k=x*bpp;
            if(bpp==4u){
                if(hdmi.order==0u){row[k]=bb;row[k+1u]=gg;row[k+2u]=rr;}
                else{row[k]=rr;row[k+1u]=gg;row[k+2u]=bb;}
                row[k+3u]=0u;
            }else{
                const uint16_t px=hdmi.order==0u?
                     (uint16_t)(((rr>>3u)<<11u)|((gg>>2u)<<5u)|(bb>>3u)):
                     (uint16_t)(((bb>>3u)<<11u)|((gg>>2u)<<5u)|(rr>>3u));
                row[k]=(uint8_t)px;row[k+1u]=(uint8_t)(px>>8u);
            }
        }
        arm_flush_cache(hdmi.kva+(uintptr_t)(y0+y)*hdmi.pitch+
                        (uintptr_t)x0*bpp,12u*bpp);
    }
    }
}

static inline uint64_t p69_count(void){
 uint64_t t;__asm__ volatile("mrs %0,cntpct_el0":"=r"(t));return t;
}
static inline uint64_t p69_freq(void){
 uint64_t t;__asm__ volatile("mrs %0,cntfrq_el0":"=r"(t));return t?t:54000000u;
}
static inline unsigned p69_microseconds(uint64_t delta){
 const uint64_t freq=p69_freq();
 return (unsigned)(delta>UINT64_MAX/1000000u?
            UINT32_MAX:((delta*1000000u)/freq));
}
void stormaga_hdmi_p69_prepare(void){
 if(p69_buffers_ready||!hdmi.ready)return;
 const uint64_t fb_bytes=(uint64_t)hdmi.pitch*hdmi.h;
 if(!fb_bytes||fb_bytes>UINT64_C(0x02800000))return;
 p69_snapshot=tlsf_malloc_aligned(tlsf,FRF_P69_SOURCE_BYTES,64u);
 p69_staged=tlsf_malloc_aligned(tlsf,(uintptr_t)fb_bytes,64u);
 if(!p69_snapshot||!p69_staged){
  if(p69_snapshot){tlsf_free(tlsf,p69_snapshot);p69_snapshot=NULL;}
  if(p69_staged){tlsf_free(tlsf,p69_staged);p69_staged=NULL;}
  kprintf("[P69] Memory unavailable; retaining P68 CPU2 fallback\n");
  return;
 }
 p69_staged_bytes=(unsigned)fb_bytes;
 __builtin_memset(p69_staged,0,p69_staged_bytes);
 __atomic_store_n(&p69_buffers_ready,1u,__ATOMIC_RELEASE);
 kprintf("[P69] Video worker RAM ready src=%u stage=%u\n",
         (unsigned)FRF_P69_SOURCE_BYTES,p69_staged_bytes);
}
static unsigned p69_usable(void){
 return __atomic_load_n(&p69_buffers_ready,__ATOMIC_ACQUIRE) &&
        __atomic_load_n(&p69_worker_online,__ATOMIC_ACQUIRE);
}
static int p69_publish(unsigned mode,const frf_p36_plane_t *plane,
                       const uint32_t *aga){
 if(!p69_usable())return 0;
 /* One replaceable job, never a queue that blocks AGA line timing.
  * Single short atomic trylock protects the C struct from torn copies.
  * CPU3 releases the lock before capturing/presenting source pixels. */
 if(__atomic_exchange_n(&p69_msg_lock,1u,__ATOMIC_ACQUIRE)){
   __atomic_add_fetch(&p69_mail_dropped,1u,__ATOMIC_RELAXED);
   return 0;
 }
 p69_msg.mode=mode;
 if(plane)p69_msg.plane=*plane;
 p69_msg.aga=aga;
 __atomic_add_fetch(&p69_msg_seq,1u,__ATOMIC_RELEASE);
 __atomic_store_n(&p69_request_mode,mode,__ATOMIC_RELEASE);
 __atomic_store_n(&p69_msg_lock,0u,__ATOMIC_RELEASE);
 __asm__ volatile("sev":::"memory");
 return 1;
}
static unsigned p69_copy_job(frf_p69_message_t *out,unsigned *seq){
 if(__atomic_exchange_n(&p69_msg_lock,1u,__ATOMIC_ACQUIRE))
    return 0;
 const unsigned n=__atomic_load_n(&p69_msg_seq,__ATOMIC_ACQUIRE);
 if(n!=*seq) *out=p69_msg;
 __atomic_store_n(&p69_msg_lock,0u,__ATOMIC_RELEASE);
 if(n==*seq)return 0;
 *seq=n;return 1;
}
/* Clean-and-copy only a contiguous block of affected output rows.
 * Keep the proven P72 cache maintenance semantics; never issue a full
 * 8MiB CIVAC flush just because a hardware cursor moved. */
static void p73_commit_dirty_rows(void){
 const unsigned bytes=hdmi.w*(hdmi.depth/8u);
 unsigned begin=UINT32_MAX;
 for(unsigned y=0;y<=hdmi.h;y++){
   const int active=y<hdmi.h&&p73_dirty.dst_dirty[y];
   if(active){
     if(begin==UINT32_MAX)begin=y;
     __builtin_memcpy((void*)(uintptr_t)(hdmi.kva+(uintptr_t)y*hdmi.pitch),
             p69_staged+(uintptr_t)y*hdmi.pitch,bytes);
   }else if(begin!=UINT32_MAX){
     arm_flush_cache(hdmi.kva+(uintptr_t)begin*hdmi.pitch,
                    (y-begin)*hdmi.pitch);
     begin=UINT32_MAX;
   }
 }
 __atomic_add_fetch(&p73_dirty_hdmi_rows,p73_dirty.dirty_dst,__ATOMIC_RELAXED);
}
/* Restore old cursor from the clean, most recently painted stage. */
static void p73_cursor_restore(const frf_p68_pointer_t *p){
 if(!p->valid||p->c.x>=hdmi.w||p->c.y>=hdmi.h)return;
 const unsigned w=p->c.dst_w>hdmi.w-p->c.x?
     hdmi.w-p->c.x:p->c.dst_w;
 const unsigned h=p->c.dst_h>hdmi.h-p->c.y?
     hdmi.h-p->c.y:p->c.dst_h;
 const unsigned db=hdmi.depth/8u;
 if(!w||!h)return;
 const unsigned n=w*db;
 for(unsigned i=0;i<h;i++){
   const uintptr_t off=(uintptr_t)(p->c.y+i)*hdmi.pitch+
                        (uintptr_t)p->c.x*db;
   __builtin_memcpy((void*)(uintptr_t)(hdmi.kva+off),p69_staged+off,n);
 }
 const uintptr_t off=(uintptr_t)p->c.y*hdmi.pitch+(uintptr_t)p->c.x*db;
 arm_flush_cache(hdmi.kva+off,(h-1u)*hdmi.pitch+n);
}
static void p73_cursor_draw(const frf_p68_pointer_t *p){
 if(!p->valid||p->c.x>=hdmi.w||p->c.y>=hdmi.h)return;
 const unsigned h=p->c.dst_h>hdmi.h-p->c.y?
     hdmi.h-p->c.y:p->c.dst_h;
 const unsigned w=p->c.dst_w>hdmi.w-p->c.x?
     hdmi.w-p->c.x:p->c.dst_w;
 if(!h||!w)return;
 const unsigned db=hdmi.depth/8u;
 for(unsigned i=0;i<h;i++){
   const unsigned y=p->c.y+i;
   frf_p68_overlay_row(p,
       (volatile uint8_t*)(uintptr_t)(hdmi.kva+(uintptr_t)y*hdmi.pitch),
       y,hdmi.w,db,hdmi.order);
 }
 const uintptr_t off=(uintptr_t)p->c.y*hdmi.pitch+(uintptr_t)p->c.x*db;
 arm_flush_cache(hdmi.kva+off,(h-1u)*hdmi.pitch+w*db);
}
static void p73_cursor_capture(const frf_p36_plane_t *plane,
                               frf_p68_pointer_t *out){
 __builtin_memset(out,0,sizeof(*out));
 frf_pi5_p96_cursor_p39_t cur={0};
 if(!p39_hvs_guest||
    !frf_pi5_p96_cursor_decode_p39(p39_hvs_guest,plane,&cur)||
    !plane->w||!plane->h)return;
 const int64_t x=((int64_t)cur.x-plane->x)*hdmi.w/plane->w;
 const int64_t y=((int64_t)cur.y-plane->y)*hdmi.h/plane->h;
 if(x<0||y<0||x>=hdmi.w||y>=hdmi.h)return;
 cur.x=(unsigned)x;cur.y=(unsigned)y;
 (void)frf_p68_capture(out,&cur,p39_hvs_guest,p39_fetch_row,NULL);
}
static unsigned p75_rtg_mode_logged;
static int p73_present_rtg(const frf_p69_message_t *job){
 frf_p36_plane_t current={0};
 if(!p39_hvs_guest||
    !frf_p36_decode_primary(p39_hvs_guest,&current)||
    !frf_p51_same(&current,&job->plane)){
     __atomic_add_fetch(&p69_unstable_dropped,1u,__ATOMIC_RELAXED);
     return -1;
 }
 const uint64_t start=p69_count();
 frf_p69_frame_t frame={0};
 /* Keep the bounded source snapshot. The guest owns source VRAM and can
  * update it at any time; our output hashes and renderer use THIS copy. */
 if(frf_p69_capture(&frame,&job->plane,p39_hvs_guest,p39_fetch_row,
              NULL,p69_snapshot,FRF_P69_SOURCE_BYTES,0u)){
   __atomic_add_fetch(&p69_invalid_dropped,1u,__ATOMIC_RELAXED);
   return -1;
 }
 frf_p36_plane_t after={0};
 if(!frf_p36_decode_primary(p39_hvs_guest,&after)||
    !frf_p51_same(&after,&job->plane)){
   __atomic_add_fetch(&p69_unstable_dropped,1u,__ATOMIC_RELAXED);
   return -1;
 }
 if(!p75_rtg_mode_logged){
    p75_rtg_mode_logged=1u;
    kprintf("[P75 P96] original layout=%u fmt=%u order=%u src=%ux%u display=%ux%u pitch=%u bytes/px=%u VRAM=%08x\n",
       job->plane.layout,job->plane.fmt,job->plane.pixel_order,
       job->plane.src_w,job->plane.src_h,job->plane.w,job->plane.h,
       job->plane.pitch,job->plane.bpp,job->plane.source_guest);
    kprintf("[P75 P96] firmware target=%ux%u pitch=%u depth=%u; CPU3 SOFTWARE SCANOUT (not direct HVS)\n",
       hdmi.w,hdmi.h,hdmi.pitch,hdmi.depth);
 }
 __atomic_store_n(&p69_copy_us,p69_microseconds(p69_count()-start),
                  __ATOMIC_RELAXED);
 const int changed=frf_p73_plan(&p73_dirty,&frame,&job->plane,
       hdmi.w,hdmi.h,hdmi.pitch,hdmi.depth/8u,hdmi.order,p69_staged_bytes);
 if(changed<0 || frf_p73_render_changed(&p73_dirty,&frame,p69_staged,
                                       p69_staged_bytes)<0){
    frf_p73_reset(&p73_dirty);
    __atomic_add_fetch(&p69_invalid_dropped,1u,__ATOMIC_RELAXED);
    return -1;
 }
 __atomic_store_n(&p69_convert_us,p69_microseconds(p69_count()-start),
                  __ATOMIC_RELAXED);
 frf_p68_pointer_t pointer={0};
 p73_cursor_capture(&job->plane,&pointer);
 const unsigned cursor_moved=!frf_p68_pointer_eq(&p73_painted,&pointer);
 if(__atomic_load_n(&p69_request_mode,__ATOMIC_ACQUIRE)!=2u){
    /* Aborted RTG frame has not reached HDMI; prevent stale row hashes
     * after a rapid native/RTG game screen handover. */
    frf_p73_reset(&p73_dirty);
    p73_painted.valid=0u;
    return -1;
 }
 if(!changed&&!cursor_moved){p81_osd_composite();return 0;} /* hotkey may still update HDMI */
 const uint64_t begin=p69_count();
 if(changed)p73_commit_dirty_rows();
 /* Old cursor pixels may have been overwritten by background damage.
  * Restore from the newly rendered *clean* stage, then draw the newest
  * hardware cursor without ever redoing a full-frame scaler. */
 p73_cursor_restore(&p73_painted);
 p73_cursor_draw(&pointer);
 p73_painted=pointer;
 p81_osd_composite();
 if(cursor_moved)
     __atomic_add_fetch(&p73_cursor_updates,1u,__ATOMIC_RELAXED);
 p71_rtg_route_mark(3u);
 const unsigned dt=p69_microseconds(p69_count()-begin);
 __atomic_store_n(&p69_present_us,dt,__ATOMIC_RELAXED);
 unsigned peak=__atomic_load_n(&p73_max_present_us,__ATOMIC_RELAXED);
 if(dt>peak)__atomic_store_n(&p73_max_present_us,dt,__ATOMIC_RELAXED);
 __atomic_add_fetch(&p69_rtg_presented,1u,__ATOMIC_RELEASE);
 ++hdmi.frame_count;
 return 0;
}
static int p69_present_native(const frf_p69_message_t *job){
 if(!job->aga)return -1;
 const uint64_t t0=p69_count();
 __builtin_memcpy(p69_snapshot,(const void*)job->aga,800u*286u*4u);
 __atomic_store_n(&p69_copy_us,p69_microseconds(p69_count()-t0),__ATOMIC_RELAXED);
 /* P104: actual VideoCore CPU3 native output MUST consume AGABoot controls.
  * P69's generic scaler bypassed scanlines, size, look and brightness.
  * The same bounded scaler already used by tested VC5 native output is
  * now used on the private staged image. CPU3 remains sole HDMI writer.
  * RTG continues using original P73 dirty-row path unchanged. */
 if(stormaga_pi5_video_blit((volatile void*)p69_staged,p69_staged_bytes,
                   hdmi.pitch,hdmi.w,hdmi.h,hdmi.depth,
                   hdmi.order,(const uint32_t*)p69_snapshot)){
   __atomic_add_fetch(&p69_invalid_dropped,1u,__ATOMIC_RELAXED);
   return -1;
 }
 __atomic_store_n(&p69_convert_us,p69_microseconds(p69_count()-t0),__ATOMIC_RELAXED);
 return 0;
}
/* Called from the genuine Pi5 PSCI CPU_ON core3 secondary entry.
 * Core3 becomes THE only scanout writer once p69_owned is published.
 * It never changes guest RAM, chip DMA/IRQs, HVS registers or JIT state. */
void stormaga_hdmi_p69_worker(void){
 __atomic_store_n(&p69_worker_online,1u,__ATOMIC_RELEASE);
 uint32_t seen=0u;
 for(;;){
  if(!__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE) ||
     !__atomic_load_n(&p69_buffers_ready,__ATOMIC_ACQUIRE)){
     __asm__ volatile("wfe":::"memory");
     continue;
  }
  frf_p69_message_t work={0};
  if(!p69_copy_job(&work,&seen)){
    __asm__ volatile("wfe":::"memory");
    continue;
  }
  const unsigned mode=work.mode;
  if(mode==2u){
    /* P73 RTG: dirty-row publish + independent cursor is COMPLETE
     * inside this call. Do not copy all 8MiB after a mouse-only update. */
    (void)p73_present_rtg(&work);
    continue;
  }
  if(mode!=1u)continue;
  /* Original P72 native AGA presentation retained for WHDLoad games. */
  if(p69_present_native(&work))continue;
  if(__atomic_load_n(&p69_request_mode,__ATOMIC_ACQUIRE)!=mode)continue;
  const uint64_t start=p69_count();
  __builtin_memcpy((void*)(uintptr_t)hdmi.kva,p69_staged,p69_staged_bytes);
  p81_osd_composite();
  arm_flush_cache(hdmi.kva,p69_staged_bytes);
  __atomic_store_n(&p69_present_us,
          p69_microseconds(p69_count()-start),__ATOMIC_RELAXED);
  __atomic_add_fetch(&p69_native_presented,1u,__ATOMIC_RELEASE);
  frf_p73_reset(&p73_dirty);
  p73_painted.valid=0u;
  ++hdmi.frame_count;
 }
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
    const unsigned clock_request=(tag==0x00030047u || tag==0x00030002u);
    if(!hdmi.ready || poisoned || !returned_id || !value)return -1;
    const uint32_t token=((uint32_t)BCM2712_VPU_PROP_PHYS|0xc0000000u)|8u;
    const uint64_t budget=clock_request?bcm2712_cntfrq()/4u:bcm2712_cntfrq()/50u;
    uint64_t start=bcm2712_cntpct();
    while(mb32(0x38u)&MBFULL) {
        if(bcm2712_cntpct()-start>=budget)return -2;
    }
    /* No unowned replies may be consumed or overwritten before launch. */
    if(!(mb32(0x18u)&MBEMPTY))return -3;
    pset(0u,32u);pset(1u,0u);pset(2u,tag);pset(3u,8u);
    /* Clock property request has one input parameter (4 bytes),
     * and an 8-byte value buffer for the clock ID and frequency. */
    pset(4u,clock_request?4u:0u);pset(5u,id);pset(6u,0u);pset(7u,0u);
    __asm__ volatile("dsb sy":::"memory");
    mbwrite(0x20u,token);
    start=bcm2712_cntpct();
    do {
        if(!(mb32(0x18u)&MBEMPTY)) {
            const uint32_t reply=mb32(0x00u);
            if(reply!=token){poisoned=1u;return -4;}
            __asm__ volatile("dsb sy":::"memory");
            if(pget(1u)!=MBOK || pget(2u)!=tag ||
                !(pget(4u)&MBOK) || (pget(4u)&65535u)<8u){
                if(clock_request)kprintf("[P80] clock tag %08x response %08x len %08x id %08x rate %u\n",
                    tag,pget(1u),pget(4u),pget(5u),pget(6u));
                return -5;
            }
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
/* P75: inspect REAL BCM2712 HVS only. Pi4 P96 guest-shadow
 * F2400000 has NO MMIO alias to this device. Linux bcm2712.dtsi:
 * hvs@107c580000, reg size 0x1a000. Register table from vc4_regs.h.
 * This checks whether a true Pi5 HVS translation is feasible, without
 * taking the live firmware channel away from working native AGA.
 */
/* P77 uses the released Pi5 AmigaOS driver, not the legacy shadow.
 * VideoCore5.card 1.2 SetSwitch and InitCard program HVS list indices
 * 0x100 (RTG), 0x200 (720x576 RGB565 native input), 0x280 (blank).
 * Read the selected list only. Do not construct, overwrite or own the
 * driver's display lists, cursor or RTG framebuffer. */
#ifndef FRF_PI5_PI4_RTG_BACKEND
#define VC5_HVS_GUEST_BASE ((uintptr_t)0xf4580000u)
#define VC5_NATIVE_W 720u
#define VC5_NATIVE_H 576u
#define VC5_NATIVE_PITCH (VC5_NATIVE_W*2u)
#define VC5_NATIVE_BYTES (VC5_NATIVE_PITCH*VC5_NATIVE_H)
static uint32_t vc5_native_base,vc5_native_size;
static unsigned vc5_sel_offset,vc5_boot_list,vc5_hvs_valid,vc5_mode_w,vc5_mode_h;
static uint32_t vc5_rtg_yields;
/* P135: has the graphics driver put the Amiga's own picture in front? VideoCore5.card 1.x: list 0x200, a plane that reads
 * the memory reserved for that picture. VideoCore.card 2.x: the empty list 0x280; its list 0x200 is the RTG screen. */
static int vc5_native_list(uint32_t list){
    if((list!=0x200u && list!=0x280u) || !vc5_native_base)return 0;
    const uintptr_t l=VC5_HVS_GUEST_BASE+0x4000u+0x200u*4u;
    unsigned v1=0u;
    for(unsigned i=5u;i<9u;i++)if(rd32le(l+4u*i)==vc5_native_base)v1=1u;
    return list==(v1?0x200u:0x280u);
}
static unsigned p81_vc5_osd_claimed;
static uint32_t p81_vc5_prior_sel;
/* P81: temporarily select the original validated firmware boot list
 * while the ARM OSD is visible. Never edit RTG/native list 100/200/280,
 * guest VRAM, or cursor memory. Restore the exact prior list on close.
 * This is a bounded ARM OSD takeover, not a translucent guest overlay. */
static int p81_vc5_osd_tick(void){
    if(!vc5_hvs_valid || !hdmi.ready)return 0;
    const uintptr_t reg=VC5_HVS_GUEST_BASE+vc5_sel_offset;
    const uint32_t full=rd32le(reg);
    const uint32_t list=full&0xfffu;
    const unsigned visible=__atomic_load_n(&p81_osd_visible,__ATOMIC_ACQUIRE);
    if(visible){
        if(!p81_vc5_osd_claimed){
            p81_vc5_prior_sel=full;
            p81_vc5_osd_claimed=1u;
            frf_post_rect_p29(0u,0u,hdmi.w,hdmi.h,4u,11u,18u);
            arm_flush_cache(hdmi.kva,(uint32_t)((uint64_t)hdmi.pitch*hdmi.h));
        }else if(list!=vc5_boot_list){
            /* Guest selected a different list during the ARM menu.
             * Remember the newest guest choice for eventual restoration. */
            p81_vc5_prior_sel=full;
        }
        p81_osd_composite();
        if(list!=vc5_boot_list){
            wr32le(reg,(full&~0xfffu)|vc5_boot_list);
            __asm__ volatile("dsb sy":::"memory");
        }
        return 1;
    }
    if(p81_vc5_osd_claimed){
        if(list==vc5_boot_list){
            wr32le(reg,p81_vc5_prior_sel);
            __asm__ volatile("dsb sy":::"memory");
        }
        p81_vc5_osd_claimed=0u;
        p81_osd_painted_generation=0u;
    }
    return 0;
}

int stormaga_vc5_native_mem(uint32_t base,uint32_t size){
    if(!base || size<VC5_NATIVE_BYTES ||
       (uint64_t)base+size>UINT64_C(0x40000000) ||
       mmu_virt2phys(base)!=base ||
       mmu_virt2phys((uintptr_t)base+VC5_NATIVE_BYTES-1u)!=
                     (uintptr_t)base+VC5_NATIVE_BYTES-1u)return -1;
    vc5_native_base=base;vc5_native_size=size;
    kprintf("[VC5] Reserved native RGB input %08x, %u bytes\n",base,size);
    return 0;
}
static void vc5_find_active_hvs(void){
    if(mmu_virt2phys(VC5_HVS_GUEST_BASE)!=UINT64_C(0x107c580000))return;
    const unsigned id=rd32le(VC5_HVS_GUEST_BASE)&255u;
    if(id!=0x53u && id!=0x54u)return;
    const unsigned d=(id==0x54u),start=d?0x100u:0x30u,step=d?0x40u:0x20u;
    for(unsigned ch=0;ch<3u;ch++){
        const unsigned off=start+step*ch;
        const uint32_t ctrl=rd32le(VC5_HVS_GUEST_BASE+off);
        if(!(ctrl&0x80000000u))continue;
        const unsigned w=((ctrl>>16)&0x1fffu)+1u;
        const unsigned h=(ctrl&0x1fffu)+1u;
        if(w<320u||w>4096u||h<200u||h>2160u)continue;
        vc5_sel_offset=off+(d?0x10u:0x0cu);
        vc5_boot_list=rd32le(VC5_HVS_GUEST_BASE+vc5_sel_offset)&0xfffu;
        vc5_hvs_valid=1u; vc5_mode_w=w; vc5_mode_h=h;
        kprintf("[VC5] HVS %02x ch%u %ux%u list=%x: direct driver path\n",
                id,ch,w,h,vc5_boot_list);
        break;
    }
}
/* P130: CPU2 hands each finished AGA frame to CPU3, which scales it into the firmware's framebuffer a row at a time
 * between HDMI sound samples. CPU2 runs the chipset: drawing there stalled it for milliseconds every frame.
 * While VideoCore5.card has its own native plane selected (list 0x200, 720 x 576 in 16 bits, stretched) the first
 * finished frame puts the firmware's full-resolution plane on instead, as the ARM menu has always done. The card
 * selects its RTG list itself when a Workbench or RTG screen comes back. */
static stormaga_p130_job_t p130_box; static volatile uint32_t p130_seq,p130_online; static uint32_t p130_take;
static int p130_ntsc,p130_win[5];
volatile uint32_t p130_frames,p130_late,p130_us;
void stormaga_hdmi_p130_frame(int ntsc,int ok,int x0,int x1,int y0,int y1){
    p130_ntsc=ntsc; p130_win[0]=ok; p130_win[1]=x0; p130_win[2]=x1; p130_win[3]=y0; p130_win[4]=y1;
}
/* P140: the menu over a Picasso96 screen. While it is open the display follows a list of ours: a copy of the driver's (its
 * picture, its pointer) and on top the firmware's framebuffer, clear but for the window and the mouse. With a 16 bit
 * framebuffer, which has no alpha, only the window's rectangle. The driver's own list stays as it is, and what the driver
 * selects meanwhile is what it gets back. A list that cannot be read: the window on a plain ground, as P132. */
#define P140_LIST 0xe40u            /* and 0xe80: the one not on show gets the changes */
#define P140_WORDS 60u
static volatile uint32_t p132_claimed,p132_prior;
static int p140_ours(uint32_t list){ return list==P140_LIST || list==P140_LIST+0x40u; }
static int p132_other(uint32_t list){ return list!=vc5_boot_list && !p140_ours(list) && !vc5_native_list(list); }
int stormaga_hdmi_window_only_p140(void){ return hdmi.depth!=32u; }
static unsigned p140_build(uint32_t *o,uint32_t list){
    const uintptr_t mem=VC5_HVS_GUEST_BASE+0x4000u; unsigned n=0u;
    uint32_t x=0u,y=0u,w=hdmi.w,h=hdmi.h; const uint32_t px=hdmi.depth/8u;
    const unsigned d0=(rd32le(VC5_HVS_GUEST_BASE)&255u)==0x54u,solid=hdmi.depth!=32u;
    for(;;){
        const uint32_t c=rd32le(mem+4u*(list+n)); const unsigned k=(c>>24)&63u;
        if(c>>31)break;
        if(!(c&(1u<<30)) || k<8u || n+k+9u>P140_WORDS || list+n+k>=0x1000u)return 0u;
        for(unsigned i=0;i<k;i++)o[n+i]=i?rd32le(mem+4u*(list+n+i)):c;
        n+=k;
    }
    if(!n || hdmi.w!=vc5_mode_w || hdmi.h!=vc5_mode_h)return 0u;
    if(solid && (!stormaga_p130_window(&x,&y,&w,&h) || !w || !h || x+w>hdmi.w || y+h>hdmi.h))return 0u;
    o[n++]=(1u<<30)|(8u<<24)|(1u<<15)|(solid&&d0?3u<<18:0u)|((hdmi.order?3u:2u)<<13)|(solid?4u:7u);
    o[n++]=y<<16|x; o[n++]=(solid&&!d0?1u<<30:0u)|(0xfffu<<4); o[n++]=((h-1u)<<16)|(w-1u); o[n++]=0xc0c0c0c0u;
    o[n++]=512u<<16|2u<<10;                                     /* line buffers of its own, behind the driver's two planes' */
    o[n++]=hdmi.phys+y*hdmi.pitch+x*px; o[n++]=hdmi.pitch; o[n++]=1u<<31;
    return n;
}
static void p132_claim(void){                                  /* CPU3, or CPU2 without it; a frame has just been finished */
    static uint32_t have[P140_WORDS],slot,count; static uint64_t at;
    if(!vc5_hvs_valid || !frf5_menu_is_open() || !stormaga_p130_bare())return;
    const uintptr_t reg=VC5_HVS_GUEST_BASE+vc5_sel_offset; const uint32_t full=rd32le(reg),cur=full&0xfffu;
    if(p132_other(cur)){ p132_prior=full; __atomic_store_n(&p132_claimed,1u,__ATOMIC_RELEASE); count=0u; }
    else if(!p132_claimed)return;
    const uint64_t t=bcm2712_cntpct();
    if(p140_ours(cur) && t-at<bcm2712_cntfrq()/20u)return;      /* the last change has been taken up by now */
    uint32_t o[P140_WORDS]; const unsigned n=p140_build(o,p132_prior&0xfffu); uint32_t to=vc5_boot_list;
    if(n){
        unsigned same=n==count && p140_ours(cur);
        for(unsigned i=0;same && i<n;i++)same=o[i]==have[i];
        if(same)return;
        slot^=1u; to=P140_LIST+0x40u*slot; count=n;
        for(unsigned i=0;i<n;i++){ have[i]=o[i]; wr32le(VC5_HVS_GUEST_BASE+0x4000u+4u*(to+i),o[i]); }
        __asm__ volatile("dsb sy":::"memory");
    }else if(cur==vc5_boot_list)return;
    at=t; wr32le(reg,(full&~0xfffu)|to); __asm__ volatile("dsb sy":::"memory");
}
static void p132_release(void){                                /* CPU2 */
    const uintptr_t reg=VC5_HVS_GUEST_BASE+vc5_sel_offset; const uint32_t list=rd32le(reg)&0xfffu;
    if(!__atomic_load_n(&p132_claimed,__ATOMIC_ACQUIRE) && !(p132_prior && p140_ours(list)))return;
    if(vc5_native_list(list)){ p132_claimed=0u; return; }               /* an Amiga screen has come to the front */
    if(frf5_menu_is_open())return;
    if(list==vc5_boot_list || p140_ours(list)){ wr32le(reg,p132_prior); __asm__ volatile("dsb sy":::"memory"); }
    p132_claimed=0u;
}
int stormaga_hdmi_rtg_p132(void){
    if(!hdmi.ready || !vc5_hvs_valid)return 0;
    return p132_claimed || p132_other(rd32le(VC5_HVS_GUEST_BASE+vc5_sel_offset)&0xfffu);
}
int stormaga_hdmi_size_p132(uint32_t *w,uint32_t *h,uint32_t *dw,uint32_t *dh){
    if(!hdmi.ready)return 0;
    *w=hdmi.w; *h=hdmi.h; *dw=vc5_mode_w?vc5_mode_w:hdmi.w; *dh=vc5_mode_h?vc5_mode_h:hdmi.h; return 1;
}
static void p130_show(void){
    p132_claim();
    if(vc5_hvs_valid && vc5_native_list(rd32le(VC5_HVS_GUEST_BASE+vc5_sel_offset)&0xfffu)){
        const uintptr_t reg=VC5_HVS_GUEST_BASE+vc5_sel_offset;
        wr32le(reg,(rd32le(reg)&~0xfffu)|vc5_boot_list);
        __asm__ volatile("dsb sy":::"memory");
    }
}
static int p130_publish(const uint32_t *aga,int bare){
    extern volatile uint32_t p84_avi_vic;
    const stormaga_p130_job_t j={.dst=(void*)hdmi.kva,.argb=aga,.bytes=hdmi.size,.pitch=hdmi.pitch,.w=hdmi.w,.h=hdmi.h,
        .depth=hdmi.depth,.order=hdmi.order,.disp_w=vc5_mode_w?vc5_mode_w:hdmi.w,.disp_h=vc5_mode_h?vc5_mode_h:hdmi.h,.vic=p84_avi_vic,
        .ntsc=p130_ntsc,.win_ok=p130_win[0],.x0=p130_win[1],.x1=p130_win[2],.y0=p130_win[3],.y1=p130_win[4],.bare=bare};
    if(!__atomic_load_n(&p130_online,__ATOMIC_ACQUIRE)){                    /* no CPU3: here, as before */
        const int rc=stormaga_p130_begin(&j); if(rc)return rc;
        while(stormaga_p130_row()){}
        arm_flush_cache(hdmi.kva,(uint32_t)((uint64_t)hdmi.pitch*hdmi.h)); p130_show(); ++hdmi.frame_count;
        return 0;
    }
    const uint32_t q=p130_seq;
    __atomic_store_n(&p130_seq,q+1u,__ATOMIC_RELEASE); __atomic_thread_fence(__ATOMIC_SEQ_CST);   /* odd: being written */
    p130_box=j;
    __atomic_store_n(&p130_seq,q+2u,__ATOMIC_RELEASE);
    return 0;
}
/* CPU3 (or CPU2, P136), called again and again: at most one row, or a part of one. 1 = did something. */
static int p130_go(int parts){
    static unsigned active; static uint64_t t0; static uint32_t row;
    if(!p130_online)__atomic_store_n(&p130_online,1u,__ATOMIC_RELEASE);
    const uint32_t q=__atomic_load_n(&p130_seq,__ATOMIC_ACQUIRE);
    if(!active){
        if(q==p130_take || (q&1u))return 0;
        const stormaga_p130_job_t j=p130_box; __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if(__atomic_load_n(&p130_seq,__ATOMIC_ACQUIRE)!=q)return 1;
        p130_take=q; t0=bcm2712_cntpct(); row=0u;
        active=stormaga_p130_begin(&j)==0;
        return 1;
    }
    if(__atomic_load_n(&p81_osd_visible,__ATOMIC_ACQUIRE)){ active=0u; return 1; }       /* the ARM menu owns the framebuffer */
    if(parts && stormaga_p130_part())return 1;
    const unsigned left=parts?hdmi.h-row-1u:stormaga_p130_row();
    arm_flush_cache(hdmi.kva+(uintptr_t)row*hdmi.pitch,hdmi.w*(hdmi.depth/8u)); ++row;
    if(!left){
        __asm__ volatile("dsb sy":::"memory"); p130_show();
        active=0u; ++p130_frames; ++hdmi.frame_count; if(q-p130_take>2u)++p130_late;
        p130_us=(uint32_t)((bcm2712_cntpct()-t0)*1000000u/bcm2712_cntfrq());
    }
    return 1;
}
int stormaga_hdmi_p130_slice(void){ return p130_go(0); }
int stormaga_hdmi_p136_part(void){ return p130_go(1); }
#endif
/* P94: Unlike P81, service host OSD even when VideoCore5 is currently
 * displaying RTG or a native AGA screen with no fresh frame. The existing
 * P81 HVS list takeover/restore remains the sole owner of this switch. */
void stormaga_hdmi_osd_service_p94(void) {
#ifndef FRF_PI5_PI4_RTG_BACKEND
    if(hdmi.ready && vc5_hvs_valid)
        (void)p81_vc5_osd_tick();
#endif
}
/* P134/P135: the HDMI mode. A Pi 5's firmware ignores hdmi_group and hdmi_mode and takes the mode the screen likes best.
 * Here it is 1280 x 720 at 50 Hz, as on the Pi 3 and Pi 4, unless config.txt says
 *   dtoverlay=vc5-hdmi,width=1920,height=1080,refresh=50      another mode, or cmdline.txt says
 *   hdmi.mode=screen                                          the one the firmware chose.
 * Emu68 26.0's bcm2712_hdmi.c does it. The firmware's framebuffer memory stays in use, laid out for the new size. Its
 * display list is for the old size and sits where a graphics driver may write, so the plane gets a list of its own. */
#ifndef FRF_PI5_PI4_RTG_BACKEND
extern _Bool bcm2712_hdmi0_get_overlay_mode(uint32_t *,uint32_t *,uint32_t *,_Bool *);
extern _Bool bcm2712_hdmi0_apply_mode(uint32_t,uint32_t,uint32_t,_Bool);
extern void bcm2712_hdmi_find_port(void);
extern uint32_t bcm2712_hdmi_port,bcm2712_hdmi_hvs_channel;
extern void stormaga_hdmi_audio_mode_p134(uint32_t w,uint32_t h,uint32_t hz);
#define P134_LIST 0xe00u
const char *p135_hdmi_state="not set";                          /* F12 > System */
uint32_t p135_hz;
static void p134_list(void){
    const uintptr_t hvs=BCM2712_PA_TO_KVA(UINT64_C(0x107c580000)),l=hvs+0x4000u+P134_LIST*4u;
    const uint32_t w=hdmi.w,h=hdmi.h; const unsigned d0=(rd32le(hvs)&255u)==0x54u;
    /* one plane, 1:1, alpha ignored; the words are VideoCore.card 2.0's and Linux's (vc6_plane_mode_set) */
    const uint32_t v[9]={
        (1u<<30)|(8u<<24)|(1u<<15)|(d0?3u<<18:0u)|((hdmi.order?3u:2u)<<13)|(hdmi.depth==32u?7u:4u),
        0u,(d0?0u:1u<<30)|(0xfffu<<4),((h-1u)<<16)|(w-1u),0xc0c0c0c0u,0u,hdmi.phys,hdmi.pitch,1u<<31};
    for(unsigned i=0;i<9u;i++)wr32le(l+4u*i,v[i]);
}
static uint32_t p138_w,p138_h; static _Bool p138_dvi; static uintptr_t p138_sel;
static void p134_mode(void){
    uint32_t w=0,h=0,hz=0; _Bool dvi=0;
    const uintptr_t hvs=BCM2712_PA_TO_KVA(UINT64_C(0x107c580000));
    const uint32_t px=hdmi.depth/8u,id=rd32le(hvs)&255u;
    if(id!=0x53u && id!=0x54u){ p135_hdmi_state="unknown display chip"; return; }
    bcm2712_hdmi_find_port();
    of_node_t *ch=dt_find_node("/chosen"); of_property_t *ba=ch?dt_find_property(ch,"bootargs"):NULL;
    if(ba && ba->op_value && find_token((const char*)ba->op_value,"hdmi.mode=screen")){ p135_hdmi_state="the screen's own"; return; }
    if(!bcm2712_hdmi0_get_overlay_mode(&w,&h,&hz,&dvi) || !w){ w=1280u; h=720u; hz=50u; }
    if((uint64_t)w*px*h>hdmi.size || w*px>MAX_PITCH){
        p135_hdmi_state="too little memory";
        kprintf("[P135] mode %ux%u not set: framebuffer %u bytes\n",w,h,hdmi.size); return;
    }
    const unsigned d0=id==0x54u,ch_=bcm2712_hdmi_hvs_channel;
    const uintptr_t sel=hvs+(d0?0x110u+ch_*0x40u:0x3cu+ch_*0x20u);
    const uint32_t ow=hdmi.w,oh=hdmi.h,op=hdmi.pitch,osel=rd32le(sel);
    hdmi.w=w; hdmi.h=h; hdmi.pitch=w*px;
    for(uint32_t i=0;i<hdmi.pitch*h/4u;i++)((volatile uint32_t*)hdmi.kva)[i]=0u;
    arm_flush_cache(hdmi.kva,hdmi.pitch*h);
    p134_list();
    __asm__ volatile("dsb sy":::"memory");
    wr32le(sel,(osel&~0xfffu)|P134_LIST);
    __asm__ volatile("dsb sy":::"memory");
    if(!bcm2712_hdmi0_apply_mode(w,h,hz,dvi)){                  /* nothing was changed: the firmware's picture again */
        p135_hdmi_state="mode refused"; hdmi.w=ow; hdmi.h=oh; hdmi.pitch=op; wr32le(sel,osel); return;
    }
    p135_hz=hz; p135_hdmi_state=bcm2712_hdmi_port?"set, HDMI1":"set, HDMI0";
    { extern void bcm2712_hdmi_mode_note(void); bcm2712_hdmi_mode_note(); }
    p138_w=w; p138_h=h; p138_dvi=dvi; p138_sel=sel;
    if(!dvi)stormaga_hdmi_audio_mode_p134(w,h,hz);
}
/* P138: does the port keep the mode? The Pi's firmware has a display driver of its own that goes on running. A screen
 * that lets its hotplug line fall while the mode changes makes it start the port again, with the mode the screen likes
 * best. Then ours is set once more; from the third time on the firmware is told to leave the display alone, as Linux
 * does (vc4_drv.c, NOTIFY_DISPLAY_DONE). CPU2, now and then. */
extern void bcm2712_hdmi_active(uint32_t *,uint32_t *,uint32_t *);
extern _Bool bcm2712_hdmi_mode_held(void);
uint32_t p138_lost,p138_done,p138_out_hz;                       /* F12 > System */
void stormaga_hdmi_watch_p138(uint64_t now,uint64_t freq){
    static uint64_t next,since,count_at; static uint32_t list=P134_LIST,frames,frame,first=1u;
    uint32_t w,h,f;
    if((int64_t)(now-next)<0)return;
    next=now+freq/10u;
    if(!p138_w)return;
    bcm2712_hdmi_active(&w,&h,&f);
    frames+=first?0u:(f-frame)&63u; frame=f;
    if(first){ first=0u; count_at=now; }
    else if(now-count_at>=freq*2u){ p138_out_hz=(uint32_t)((frames*freq+(now-count_at)/2u)/(now-count_at)); frames=0u; count_at=now; }
    if(bcm2712_hdmi_mode_held()){ since=0u; list=rd32le(p138_sel)&0xfffu; return; }
    if(!since){ since=now; return; }
    if(now-since<freq || p138_lost>=8u)return;                  /* the firmware first has to finish */
    since=0u; p138_lost++;
    if(p138_lost>=3u && !p138_done){
        pset(0u,28u);pset(1u,0u);pset(2u,0x00030066u);pset(3u,0u);pset(4u,0u);pset(5u,0u);pset(6u,0u);
        p138_done=mailbox_call()?2u:1u;
    }
    kprintf("[P138] HDMI was %ux%u, set again (%u, display done %u)\n",w,h,p138_lost,p138_done);
    p134_list();
    wr32le(p138_sel,(rd32le(p138_sel)&~0xfffu)|list);
    __asm__ volatile("dsb sy":::"memory");
    const _Bool ok=bcm2712_hdmi0_apply_mode(p138_w,p138_h,p135_hz,p138_dvi);
    { extern void bcm2712_hdmi_mode_note(void); bcm2712_hdmi_mode_note(); }
    if(ok && !p138_dvi)stormaga_hdmi_audio_mode_p134(p138_w,p138_h,p135_hz);
}
int p138_text(uint32_t *w,uint32_t *h){                         /* 1: still our mode */
    uint32_t f;
    bcm2712_hdmi_active(w,h,&f);
    return p138_w && bcm2712_hdmi_mode_held();
}
#endif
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
#ifndef FRF_PI5_PI4_RTG_BACKEND
    p134_mode();
    w=hdmi.w; h=hdmi.h; pitch=hdmi.pitch;
    vc5_find_active_hvs();
#endif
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
        p[0]=b;p[1]=g;p[2]=r;p[3]=255u;                       /* solid: a 32-bit plane may use alpha */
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
static void p127_devices(uint32_t x,uint32_t y,uint32_t step){
    volatile uint8_t *q=frf_usb_p127_midi(); char l[64];
    for(unsigned i=0;i<8u;i++){ unsigned n=0; for(;n<63u;n++){ const uint8_t c=q?q[0x800u+64u*i+n]:0u; if(!c)break; l[n]=(char)c; } l[n]=0; stormaga_hdmi_text(x,y+step*i,l); }
}
/* Compact information POST, held for at least 2 seconds while the
 * Amiga CPU starts. The guest video is never permanently overlaid. */
static void frf_post_rect_p29(uint32_t x,uint32_t y,
        uint32_t w,uint32_t h,uint8_t r,uint8_t g,uint8_t b){
    for(uint32_t yy=y;yy<y+h && yy<hdmi.h;yy++)
        for(uint32_t xx=x;xx<x+w && xx<hdmi.w;xx++)
            paint(xx,yy,r,g,b);
}
/* P112 little-endian CPU1 telemetry is byte-addressed across the
 * Pi5 LE/BE boundary; never read it as an unaligned host uint32_t. */
static uint32_t __attribute__((unused)) p112_ring_u32(const volatile pi5_usb_ring_v130_t *r,
                             unsigned off) {
    if(!r || off>4092u)return 0u;
    return (uint32_t)r->b[off]|
           ((uint32_t)r->b[off+1u]<<8u)|
           ((uint32_t)r->b[off+2u]<<16u)|
           ((uint32_t)r->b[off+3u]<<24u);
}
static void p81_osd_composite(void) {
    if(!hdmi.ready || hdmi.h<506u)return;
    const unsigned visible=__atomic_load_n(&p81_osd_visible,__ATOMIC_ACQUIRE);
    const unsigned gen=__atomic_load_n(&p81_osd_generation,__ATOMIC_ACQUIRE);
    /* P108: diagnostics must show LIVE keyboard/mouse/pad movement while
     * the controller synchronises. Repaint at most 4 times per second. */
    static uint64_t p108_osd_next_refresh=0u;
    if(visible){
        uint64_t now=0u,hz=0u;
        __asm__ volatile("mrs %0,cntpct_el0":"=r"(now));
        __asm__ volatile("mrs %0,cntfrq_el0":"=r"(hz));
        if(!hz)hz=54000000u;
        if(gen==p81_osd_painted_generation && now<p108_osd_next_refresh)return;
        p108_osd_next_refresh=now+hz/4u;
    }
    if(!visible){
        if(gen==p81_osd_painted_generation)return;
        /* The unmodified clean screen is retained by the CPU3 renderer. */
#ifdef FRF_PI5_PI4_RTG_BACKEND
        if(p69_staged && p69_staged_bytes>=506u*hdmi.pitch){
            __builtin_memcpy((void*)(uintptr_t)hdmi.kva,p69_staged,506u*hdmi.pitch);
            p73_cursor_draw(&p73_painted);
            arm_flush_cache(hdmi.kva,506u*hdmi.pitch);
        }
#endif
        p81_osd_painted_generation=gen;
        return;
    }
    frf_post_rect_p29(0u,0u,hdmi.w,506u,3u,11u,20u);
    frf_post_rect_p29(0u,0u,hdmi.w,3u,45u,175u,212u);
    stormaga_hdmi_text(12u,8u,"PI5 ARM DIAGNOSTICS - LALT + LSHIFT + F12");
    stormaga_hdmi_text(12u,30u,"RESET: LEFT CTRL + LEFT SHIFT + F11 (PRESS)");
    extern volatile uint32_t p78_audio_state,p79_clock_hz,p80_clock_diag;
    char hx[9];
    stormaga_hdmi_text(12u,51u,"HDMI AUDIO");
    frf_post_hex_p32(p78_audio_state,hx);stormaga_hdmi_text(154u,51u,hx);
    stormaga_hdmi_text(290u,51u,"CLOCK");
    frf_post_hex_p32(p79_clock_hz,hx);stormaga_hdmi_text(364u,51u,hx);
    stormaga_hdmi_text(504u,51u,"FW");
    frf_post_hex_p32(p80_clock_diag,hx);stormaga_hdmi_text(560u,51u,hx);
    extern volatile uint32_t p81_measured_id,p81_measured_hz,
                             p81_nominal_id,p81_nominal_hz;
    stormaga_hdmi_text(12u,76u,"MEAS ID");
    frf_post_hex_p32(p81_measured_id,hx);stormaga_hdmi_text(112u,76u,hx);
    stormaga_hdmi_text(260u,76u,"HZ");
    frf_post_hex_p32(p81_measured_hz,hx);stormaga_hdmi_text(306u,76u,hx);
    stormaga_hdmi_text(460u,76u,"NOM ID");
    frf_post_hex_p32(p81_nominal_id,hx);stormaga_hdmi_text(546u,76u,hx);
    stormaga_hdmi_text(700u,76u,"HZ");
    frf_post_hex_p32(p81_nominal_hz,hx);stormaga_hdmi_text(746u,76u,hx);
    extern volatile uint32_t p84_avi_header,p84_avi_vic,p84_avi_status,
                             p84_canvas_wh,p84_mode_hz;
    stormaga_hdmi_text(12u,101u,"AVI");
    frf_post_hex_p32(p84_avi_header,hx);stormaga_hdmi_text(62u,101u,hx);
    stormaga_hdmi_text(210u,101u,"VIC");
    frf_post_hex_p32(p84_avi_vic,hx);stormaga_hdmi_text(260u,101u,hx);
    stormaga_hdmi_text(408u,101u,"CANVAS");
    frf_post_hex_p32(p84_canvas_wh,hx);stormaga_hdmi_text(494u,101u,hx);
    stormaga_hdmi_text(646u,101u,"PIXEL");
    frf_post_hex_p32(p84_mode_hz,hx);stormaga_hdmi_text(724u,101u,hx);
    stormaga_hdmi_text(874u,101u,"PKT");
    frf_post_hex_p32(p84_avi_status,hx);stormaga_hdmi_text(924u,101u,hx);
    extern volatile uint32_t p86_avi_word0,p86_avi_word1,p86_avi_word2,p86_avi_check,
                             p86_audio_cfg,p86_audio_status,p86_mai_ctl,p86_n,p86_cts,
                             p86_mai_writes,p78_audio_frames;
    stormaga_hdmi_text(12u,126u,"AVI0");
    frf_post_hex_p32(p86_avi_word0,hx);stormaga_hdmi_text(74u,126u,hx);
    stormaga_hdmi_text(214u,126u,"AVI1");
    frf_post_hex_p32(p86_avi_word1,hx);stormaga_hdmi_text(276u,126u,hx);
    stormaga_hdmi_text(414u,126u,"AVI2");
    frf_post_hex_p32(p86_avi_word2,hx);stormaga_hdmi_text(476u,126u,hx);
    stormaga_hdmi_text(614u,126u,"SUM");
    frf_post_hex_p32(p86_avi_check,hx);stormaga_hdmi_text(666u,126u,hx);
    stormaga_hdmi_text(816u,126u,"CFG");
    frf_post_hex_p32(p86_audio_cfg,hx);stormaga_hdmi_text(870u,126u,hx);
    stormaga_hdmi_text(12u,151u,"MAI");
    frf_post_hex_p32(p86_mai_ctl,hx);stormaga_hdmi_text(64u,151u,hx);
    stormaga_hdmi_text(206u,151u,"N");
    frf_post_hex_p32(p86_n,hx);stormaga_hdmi_text(230u,151u,hx);
    stormaga_hdmi_text(364u,151u,"CTS");
    frf_post_hex_p32(p86_cts,hx);stormaga_hdmi_text(422u,151u,hx);
    stormaga_hdmi_text(564u,151u,"WR");
    frf_post_hex_p32(p86_mai_writes,hx);stormaga_hdmi_text(600u,151u,hx);
    stormaga_hdmi_text(746u,151u,"FR");
    frf_post_hex_p32(p78_audio_frames,hx);stormaga_hdmi_text(782u,151u,hx);
    stormaga_hdmi_text(926u,151u,"ST");
    frf_post_hex_p32(p86_audio_status,hx);stormaga_hdmi_text(962u,151u,hx);
    extern volatile uint32_t p87_audio_lines,p87_audio_returned,p87_audio_full16,
                             p87_ring_fill,p78_audio_underruns,p78_audio_drops;
    stormaga_hdmi_text(12u,178u,"LINES");
    frf_post_hex_p32(p87_audio_lines,hx);stormaga_hdmi_text(86u,178u,hx);
    stormaga_hdmi_text(222u,178u,"PCM");
    frf_post_hex_p32(p87_audio_returned,hx);stormaga_hdmi_text(274u,178u,hx);
    stormaga_hdmi_text(410u,178u,"FULL16");
    frf_post_hex_p32(p87_audio_full16,hx);stormaga_hdmi_text(488u,178u,hx);
    stormaga_hdmi_text(626u,178u,"BUF");
    frf_post_hex_p32(p87_ring_fill,hx);stormaga_hdmi_text(676u,178u,hx);
    stormaga_hdmi_text(816u,178u,"UND");
    frf_post_hex_p32(p78_audio_underruns,hx);stormaga_hdmi_text(862u,178u,hx);
    stormaga_hdmi_text(1006u,178u,"DROP");
    frf_post_hex_p32(p78_audio_drops,hx);stormaga_hdmi_text(1068u,178u,hx);
    volatile pi5_usb_ring_v130_t *pad_ring=frf_usb_p31_ring();
    const unsigned pad=pad_ring?pad_ring->b[0xf91u]:0u;
    const unsigned seq=pad_ring?pad_ring->b[0xf90u]:0u;
    const unsigned diag=pad_ring?pad_ring->b[0xf92u]:0u;
    const unsigned reports=pad_ring?pad_ring->b[0xf93u]:0u;
    stormaga_hdmi_text(12u,203u,"USB PAD");
    frf_post_hex_p32(pad,hx);stormaga_hdmi_text(106u,203u,hx);
    stormaga_hdmi_text(266u,203u,"SEQ");
    frf_post_hex_p32(seq,hx);stormaga_hdmi_text(324u,203u,hx);
    stormaga_hdmi_text(482u,203u,"HID");
    frf_post_hex_p32(diag,hx);stormaga_hdmi_text(540u,203u,hx);
    stormaga_hdmi_text(690u,203u,"RPT");
    frf_post_hex_p32(reports,hx);stormaga_hdmi_text(738u,203u,hx);
    stormaga_hdmi_text(882u,203u,"JOY1");
    frf_post_hex_p32(p89_usb_joy1dat_guest(),hx);stormaga_hdmi_text(948u,203u,hx);
    /* P94 gamepad identification telemetry: physical USB VID/PID,
     * not guessed product names. Needed when a controller fails to parse. */
    const uint32_t vidpid=pad_ring?(
         ((uint32_t)pad_ring->b[0xf94u]<<24u)|
         ((uint32_t)pad_ring->b[0xf95u]<<16u)|
         ((uint32_t)pad_ring->b[0xf96u]<<8u)|
         (uint32_t)pad_ring->b[0xf97u]):0u;
    stormaga_hdmi_text(1050u,203u,"ID");
    frf_post_hex_p32(vidpid,hx);stormaga_hdmi_text(1080u,203u,hx);
    /* P94 diagnostics: confirm whether Amiga C:agaboot actually reaches
     * $DFF1F2 trap, and whether CPU1 hotkey event reaches CPU2. */
    extern volatile uint32_t p93_agaboot_commands,p93_agaboot_last;
    extern volatile uint32_t p90_osd_receipts;
    stormaga_hdmi_text(12u,230u,"AGABOOT");
    frf_post_hex_p32(p93_agaboot_commands,hx);
    stormaga_hdmi_text(112u,230u,hx);
    stormaga_hdmi_text(270u,230u,"LAST");
    frf_post_hex_p32(p93_agaboot_last,hx);
    stormaga_hdmi_text(340u,230u,hx);
    stormaga_hdmi_text(495u,230u,"OSD RX");
    frf_post_hex_p32(p90_osd_receipts,hx);
    stormaga_hdmi_text(585u,230u,hx);
    stormaga_hdmi_text(745u,230u,"MOUSE RX");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xf98u]:0u,hx);
    stormaga_hdmi_text(860u,230u,hx);
    stormaga_hdmi_text(1000u,230u,"PAD RX");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xf99u]:0u,hx);
    stormaga_hdmi_text(1090u,230u,hx);
    stormaga_hdmi_text(12u,252u,"KBD RX");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xf9au]:0u,hx);
    stormaga_hdmi_text(100u,252u,hx);
    stormaga_hdmi_text(258u,252u,"KBD BAD");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xf9bu]:0u,hx);
    stormaga_hdmi_text(358u,252u,hx);
    stormaga_hdmi_text(512u,252u,"KBD STATUS");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xc00u]:0u,hx);
    stormaga_hdmi_text(644u,252u,hx);
    stormaga_hdmi_text(816u,252u,"USB STAGE");
    frf_post_hex_p32(pad_ring?pad_ring->b[9u]:0u,hx);
    stormaga_hdmi_text(942u,252u,hx);
    stormaga_hdmi_text(12u,277u,"PAD RAW");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfa0u]:0u,hx);
    stormaga_hdmi_text(110u,277u,hx);
    stormaga_hdmi_text(255u,277u,"RAW0");
    const uint32_t p109_head=pad_ring?(
         ((uint32_t)pad_ring->b[0xfa1u]<<24u)|
         ((uint32_t)pad_ring->b[0xfa2u]<<16u)|
         ((uint32_t)pad_ring->b[0xfa3u]<<8u)|
         (uint32_t)pad_ring->b[0xfa4u]):0u;
    frf_post_hex_p32(p109_head,hx);
    stormaga_hdmi_text(315u,277u,hx);
    stormaga_hdmi_text(495u,277u,"UNKNOWN");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfa7u]:0u,hx);
    stormaga_hdmi_text(595u,277u,hx);
    stormaga_hdmi_text(758u,277u,"OVERFLOW");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfa8u]:0u,hx);
    stormaga_hdmi_text(867u,277u,hx);
    stormaga_hdmi_text(1010u,277u,"P116");
    stormaga_hdmi_text(12u,302u,"KBD ID");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfc1u]:0u,hx);
    stormaga_hdmi_text(98u,302u,hx);
    stormaga_hdmi_text(245u,302u,"9B RX");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfc3u]:0u,hx);
    stormaga_hdmi_text(328u,302u,hx);
    stormaga_hdmi_text(475u,302u,"KBD BAD");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfc2u]:0u,hx);
    stormaga_hdmi_text(580u,302u,hx);
    stormaga_hdmi_text(733u,302u,"SW ACK");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfc4u]:0u,hx);
    stormaga_hdmi_text(830u,302u,hx);
    stormaga_hdmi_text(955u,302u,"SW ERR");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfc5u]:0u,hx);
    stormaga_hdmi_text(1060u,302u,hx);
    stormaga_hdmi_text(12u,327u,"PORT EV0/1");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfb0u]:0u,hx);
    stormaga_hdmi_text(152u,327u,hx);
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfb1u]:0u,hx);
    stormaga_hdmi_text(258u,327u,hx);
    stormaga_hdmi_text(410u,327u,"KBD TD0/1");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfb2u]:0u,hx);
    stormaga_hdmi_text(550u,327u,hx);
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfb3u]:0u,hx);
    stormaga_hdmi_text(655u,327u,hx);
    stormaga_hdmi_text(820u,327u,"P0/P1");
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfb6u]:0u,hx);
    stormaga_hdmi_text(910u,327u,hx);
    frf_post_hex_p32(pad_ring?pad_ring->b[0xfb7u]:0u,hx);
    stormaga_hdmi_text(1010u,327u,hx);
    p127_devices(12u,352u,19u);                               /* P127: every USB device, as port path, ids, speed, use */
    arm_flush_cache(hdmi.kva,506u*hdmi.pitch);
    p81_osd_painted_generation=gen;
}
/* P92: Restore the P35 Future Retro Fusion logo, but make the independent
 * POST panel match the Pi4 compact display. The content is drawn only while
 * the P29 boot marker owns the firmware HDMI scanout; it is NEVER a runtime
 * overlay on RTG, AGA or Workbench. The existing CPU3/RTG handoff is unchanged.
 * This intentionally reuses the exact P35 vector logo; no external assets.
 */
/* P94: actual user supplied 1448x1086 Pi5 splash converted to
 * high fidelity 1280x720 RGB565. Preserve full EMU68AGA/BARE METAL/Pi5 art,
 * FRF chip emblem and checkered sphere. No fabricated procedural replacement.
 * Native ELF .rodata binary embedding, no filesystem needed at ARM boot.
 */
__asm__(
    ".pushsection .rodata\n"
    ".balign 64\n"
    ".global frf_p94_image_start\n"
    "frf_p94_image_start:\n"
    ".incbin \"/home/user/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68_p92_splash_post_from_p90/src/stormaga/assets/pi5_splash_user_1280x720_rgb565.bin\"\n"
    ".global frf_p94_image_end\n"
    "frf_p94_image_end:\n"
    ".popsection\n"
);
extern const uint8_t frf_p94_image_start[];
extern const uint8_t frf_p94_image_end[];
static void frf_p94_image_paint(void){
    if(!hdmi.ready)return;
    const uint32_t iw=1280u,ih=720u;
    if(((uintptr_t)frf_p94_image_end-(uintptr_t)frf_p94_image_start)!=iw*ih*2u)
        return;
    const uint32_t w=hdmi.w,h=hdmi.h;
    for(uint32_t y=0;y<h;y++){
        const uint32_t sy=(uint32_t)((uint64_t)y*ih/h);
        const uint8_t *row=frf_p94_image_start+sy*iw*2u;
        for(uint32_t x=0;x<w;x++){
            const uint32_t sx=(uint32_t)((uint64_t)x*iw/w);
            const uint16_t rgb=(uint16_t)row[2u*sx]|
                        ((uint16_t)row[2u*sx+1u]<<8u);
            const uint8_t r=(uint8_t)(((rgb>>11u)&31u)*255u/31u);
            const uint8_t g=(uint8_t)(((rgb>>5u)&63u)*255u/63u);
            const uint8_t b=(uint8_t)((rgb&31u)*255u/31u);
            paint(x,y,r,g,b);
        }
    }
}
/* P118: CPU1 LE exception mailbox (pi5_usb_core1_entry_p32.S):
 * b[13]=b[9]=0xF0 EL1 vector / 0xF2 EL2 vector, then 64-bit LE ESR at
 * +24, ELR at +32, FAR at +40. Read bytewise (BE CPU0, uncached ring). */
static uint32_t frf_p118_fault_sig;
static uint32_t frf_p118_le32(const volatile uint8_t *p){
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|
           ((uint32_t)p[3]<<24);
}
static unsigned p131_art;                          /* the artwork is on the screen already */
static void frf_post_repaint_p29(void){
    if(!hdmi.ready || !frf_post_visible_p29 || frf_post_complete_p29)return;
    if(!p131_art){ frf_p94_image_paint(); p131_art=1u; }
    extern volatile uint32_t p78_audio_state,p84_avi_vic;
    volatile pi5_usb_ring_v130_t *ring=frf_usb_p31_ring(); volatile uint8_t *q=frf_usb_p127_midi();
    static stormaga_post_t p; const uint32_t e=frf_usb_err_p32;
    p.build="EMU68AGA PI5  P140 / AGA-STORM"; p.w=hdmi.w; p.h=hdmi.h; p.depth=hdmi.depth; p.vic=p84_avi_vic;
    p.stage=frf_post_stage_p29; p.online=ring!=0 && frf_usb_rc_p32==0u && ring->b[9]!=0xa0u && frf_usb_ready_p32;
    p.err=frf_usb_rc_p32?frf_usb_rc_p32&255u:e; p.audio=__atomic_load_n(&p78_audio_state,__ATOMIC_RELAXED);
    p.fault=ring && (e==0xf0u||e==0xf2u);
    if(ring){
        p.pad_id=((uint32_t)ring->b[0xf94u]<<24u)|((uint32_t)ring->b[0xf95u]<<16u)|((uint32_t)ring->b[0xf96u]<<8u)|ring->b[0xf97u];
        p.esr=frf_p118_le32(&ring->b[24]); p.elr=frf_p118_le32(&ring->b[32]);
        p.far_lo=frf_p118_le32(&ring->b[40]); p.far_hi=frf_p118_le32(&ring->b[44]);
    }
    for(unsigned i=0;i<8u;i++){ unsigned n=0; for(;q && n<63u;n++){ const uint8_t c=q[0x800u+64u*i+n]; if(!c)break; p.dev[i][n]=(char)c; } p.dev[i][n]=0; }
    stormaga_post_draw(&p,frf_post_rect_p29);
    arm_flush_cache(hdmi.kva,(uint32_t)((uint64_t)hdmi.pitch*hdmi.h));
}

void stormaga_hdmi_usb_p32(uint32_t psci_rc,unsigned stage,
                           unsigned error,unsigned ring_ready){
    volatile pi5_usb_ring_v130_t *fr_p118=frf_usb_p31_ring();
    const uint32_t sig_p118=(fr_p118 && (error&255u)>=0xf0u)?
        (frf_p118_le32(&fr_p118->b[24])^frf_p118_le32(&fr_p118->b[32])^
         frf_p118_le32(&fr_p118->b[40])):0u;
    static uint8_t list_p127; volatile uint8_t *lq=frf_usb_p127_midi(); const uint8_t ls=lq?lq[0x15]:0u;
    if(ls==list_p127 && frf_p118_fault_sig==sig_p118 &&
       frf_usb_rc_p32==psci_rc &&
       frf_usb_stage_p32==(stage&255u) &&
       frf_usb_err_p32==(error&255u) &&
       frf_usb_ready_p32==(ring_ready?1u:0u))return;
    frf_p118_fault_sig=sig_p118; list_p127=ls;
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
    p131_art=0u;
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
static __attribute__((unused)) void frf_p40_osd(void){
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
    stormaga_hdmi_text(1130u,top+9u,"P68 RTG");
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
    if(__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE))return;
    arm_flush_cache(addr,bytes);
}
/* Only CPU2 writes actual HDMI. Bulk rows are cursor-free in RAM,
 * and the current painted pointer is composited over every changed row. */
static void p68_rtg_flush(uintptr_t addr,unsigned bytes){
    const uintptr_t off=addr-(uintptr_t)p68_clean;
    if(!p68_clean||off>=p68_clean_bytes||bytes>p68_clean_bytes-off)return;
    volatile uint8_t *dst=(volatile uint8_t*)(hdmi.kva+off);
    __builtin_memcpy((void*)dst,(const void*)addr,bytes);
    const unsigned y=(unsigned)(off/hdmi.pitch);
    if(p68_clean_valid)
        frf_p68_overlay_row(&p68_cursor.painted,dst,y,hdmi.w,hdmi.depth/8u,hdmi.order);
    arm_flush_cache((uintptr_t)dst,bytes);
}
static uint32_t p64_slice_us_peak,p64_slice_over_budget,p64_slice_count;
static unsigned p64_last_source_w,p64_last_source_h;
/* P66 non-invasive RTG progress diagnosis. */
static uint32_t p66_rtg_absent_frames,p66_rtg_aborted_absence;
static uint32_t p66_rtg_failed_frames,p66_rtg_wall_ms;
static uint64_t p66_rtg_start_ticks;
/* Independent P66 evidence sampled from the AGA *source*, before any
 * HDMI scaling or cursor/HUD drawing. Strided every eighth pixel. */
static uint32_t p66_native_samples,p66_native_colored,p66_native_varying;
static uint32_t p66_native_first,p66_sample_frame,p66_scan_count;
void stormaga_hdmi_rtg_slice_p64(void){
    if(__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE))return;
    if(p68_clean_valid&&!p64_native.active&&frf_p68_pending(&p68_cursor)){
        frf_p68_step(&p68_cursor,p68_clean,(volatile uint8_t*)hdmi.kva,
              hdmi.w,hdmi.h,hdmi.pitch,hdmi.depth/8u,hdmi.order,p64_rtg_flush);
        return;
    }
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
        if(p68_clean&&!p68_clean_valid)p68_clean_valid=1u;
        p39_native_owns=0u;
        frf_p61_commit_rtg(&p61_owner);
        p64_last_source_w=p64_rtg.plane.src_w;
        p64_last_source_h=p64_rtg.plane.src_h;
        ++p39_rtg_rendered;
        p71_rtg_route_mark(2u);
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
    }else if(rc<0){
        ++p39_rtg_invalid;
        ++p66_rtg_failed_frames;
    }
    if(rc==1&&task==&p64_rtg) {
        const uint64_t hz=bcm2712_cntfrq();
        const uint64_t dt=bcm2712_cntpct()-p66_rtg_start_ticks;
        p66_rtg_wall_ms=(uint32_t)(hz?
                          (dt/(hz/1000u?hz/1000u:1u)):0u);
    }
}
unsigned stormaga_hdmi_rtg_pending_p64(void){
    if(__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE))return 0u;
    return p64_rtg.active||p64_native.active||
       (p68_clean_valid&&frf_p68_pending(&p68_cursor));
}
void stormaga_hdmi_rtg_diag_p64(unsigned lines){
#if FRF_PI5_P70_QUIET_VIDEO
    (void)lines;
    return;
#endif
#ifdef FRF_PI5_P40_DIAG
    if(__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE))return;
    if(!hdmi.ready||!p61_owner.rtg_presented||
       frf_post_visible_p29)return;
    if(p61_owner.native_after_rtg){
        /* P66: this HUD refreshes on ~4096 real CPU2 scanlines,
         * regardless of frame changes. CPU0 counters and a sampled
         * guest SR/INT64 come from genuine JIT dispatch boundaries.
         * Never claim that an unchanged sampled PC proves STOP. */
        extern volatile uint32_t frf_guest_pc_boundary_v21;
        extern volatile uint32_t frf_cpu_block_sample_seq_v21;
        extern volatile uint32_t frf_irq_entry_seq_v21;
        extern volatile uint32_t frf_guest_sr_boundary_p66;
        extern volatile uint64_t frf_guest_int64_boundary_p66;
        extern volatile uint64_t frf_cpu0_dispatch_ticks_p66;
        extern volatile uint32_t frf_irq_last_mask_v22;
        extern volatile uint32_t frf_irq_last_level_v21;
        extern volatile uint32_t p66_chip_generation;
        extern volatile uint32_t p66_cop_pc,p66_cop_wait,p66_chip_ena;
        extern volatile uint32_t p66_chip_dma,p66_chip_bpl,p66_chip_req;
        extern volatile uint32_t p66_chip_ipl,p66_chip_bplpt0;
        const uint64_t t=__atomic_load_n(
                  &frf_cpu0_dispatch_ticks_p66,__ATOMIC_ACQUIRE);
        const uint64_t now=bcm2712_cntpct();
        const uint64_t hz=bcm2712_cntfrq();
        const uint32_t idle_ms=(uint32_t)(
             !t||t>now||!hz?UINT32_MAX:
             ((now-t)/ (hz/1000u?hz/1000u:1u)));
        frf_post_rect_p29(0u,0u,hdmi.w,182u,2u,7u,13u);
        frf_p40_text_hex(4u,2u,"JPC",frf_guest_pc_boundary_v21);
        frf_p40_text_hex(174u,2u,"SEQ",frf_cpu_block_sample_seq_v21);
        frf_p40_text_hex(344u,2u,"IRQ",frf_irq_entry_seq_v21);
        frf_p40_text_hex(514u,2u,"LINE",lines);
        frf_p40_text_hex(684u,2u,"NFR",p64_native.committed_frames);
        frf_p40_text_hex(854u,2u,"AGE",idle_ms);
        frf_p40_text_hex(4u,22u,"SR",frf_guest_sr_boundary_p66);
        frf_p40_text_hex(174u,22u,"INT",(unsigned)(
                          frf_guest_int64_boundary_p66&0xffffffffu));
        frf_p40_text_hex(344u,22u,"IPL",p66_chip_ipl);
        frf_p40_text_hex(514u,22u,"MASK",frf_irq_last_mask_v22);
        frf_p40_text_hex(684u,22u,"LVL",frf_irq_last_level_v21);
        frf_p40_text_hex(854u,22u,"EPO",p66_chip_generation);
        frf_p40_text_hex(4u,42u,"DMA",p66_chip_dma);
        frf_p40_text_hex(174u,42u,"BPL",p66_chip_bpl);
        frf_p40_text_hex(344u,42u,"ENA",p66_chip_ena);
        frf_p40_text_hex(514u,42u,"REQ",p66_chip_req);
        frf_p40_text_hex(684u,42u,"COP",p66_cop_pc);
        frf_p40_text_hex(854u,42u,"WAIT",p66_cop_wait);
        frf_p40_text_hex(1024u,42u,"BP0",p66_chip_bplpt0);
        frf_p40_text_hex(4u,62u,"SMP",p66_native_samples);
        frf_p40_text_hex(174u,62u,"COL",p66_native_colored);
        frf_p40_text_hex(344u,62u,"VAR",p66_native_varying);
        frf_p40_text_hex(514u,62u,"PIX",p66_native_first);
        frf_p40_text_hex(684u,62u,"GEN",p66_sample_frame);
        frf_p40_text_hex(854u,62u,"SLW",p64_slice_us_peak);
        extern uint64_t p67_poll_last,p67_poll_prev;
        extern uint32_t p67_poll_count,p67_poll_changes;
        extern uint64_t stormaga_p67_last_write(void);
        const uint64_t a=__atomic_load_n(&p67_poll_last,__ATOMIC_ACQUIRE);
        const uint64_t b=__atomic_load_n(&p67_poll_prev,__ATOMIC_RELAXED);
        const uint64_t wr=stormaga_p67_last_write();
        frf_p40_text_hex(4u,82u,"RD",(unsigned)(a>>32u));
        frf_p40_text_hex(174u,82u,"VAL",(unsigned)a);
        frf_p40_text_hex(344u,82u,"CNT",__atomic_load_n(&p67_poll_count,__ATOMIC_RELAXED));
        frf_p40_text_hex(514u,82u,"CHG",__atomic_load_n(&p67_poll_changes,__ATOMIC_RELAXED));
        frf_p40_text_hex(684u,82u,"PRE",(unsigned)(b>>32u));
        frf_p40_text_hex(854u,82u,"PV",(unsigned)b);
        frf_p40_text_hex(4u,102u,"WR",(unsigned)(wr>>32u));
        frf_p40_text_hex(174u,102u,"WV",(unsigned)wr);
        extern volatile uint32_t p68_guest_opcode[4],p68_guest_regs[8];
        extern volatile uint32_t p68_guest_probe_pc,p68_guest_probe_valid,p68_guest_probe_pa;
        frf_p40_text_hex(4u,122u,"PC",p68_guest_probe_pc);
        frf_p40_text_hex(174u,122u,"OK",p68_guest_probe_valid);
        frf_p40_text_hex(344u,122u,"PA",p68_guest_probe_pa);
        for(unsigned i=0;i<4u;i++)
            frf_p40_text_hex(514u+170u*i,122u,"OP",p68_guest_opcode[i]);
        for(unsigned i=0;i<4u;i++)
            frf_p40_text_hex(4u+170u*i,142u,"D",p68_guest_regs[i]);
        for(unsigned i=0;i<4u;i++)
            frf_p40_text_hex(4u+170u*i,162u,"A",p68_guest_regs[i+4u]);
        arm_flush_cache(hdmi.kva,182u*hdmi.pitch);
        return;
    }
    /* Production RTG no debug overlay over live Workbench. Native HUD
     * remains available for the WHDLoad investigation. */
    return;
    const unsigned dy=hdmi.h-40u;
    frf_post_rect_p29(0u,dy,hdmi.w,40u,2u,7u,13u);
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
    frf_p40_text_hex(1704u,dy+2u,"SLOW",p64_slice_us_peak);
    frf_p40_text_hex(4u,dy+22u,"PHASE",p64_rtg.phase);
    frf_p40_text_hex(174u,dy+22u,"Y",p64_rtg.y);
    frf_p40_text_hex(344u,dy+22u,"ABS",p66_rtg_absent_frames);
    frf_p40_text_hex(514u,dy+22u,"CANC",p66_rtg_aborted_absence);
    frf_p40_text_hex(684u,dy+22u,"ERR",p66_rtg_failed_frames);
    frf_p40_text_hex(854u,dy+22u,"MS",p66_rtg_wall_ms);
    frf_p40_text_hex(1024u,dy+22u,"SLIC",p64_rtg.steps);
    frf_p40_text_hex(1194u,dy+22u,"NEW",p64_rtg.changed_rows);
    arm_flush_cache(hdmi.kva+(uintptr_t)dy*hdmi.pitch,40u*hdmi.pitch);
#else
    (void)lines;
#endif
}
int stormaga_hdmi_present_p39(const uint32_t *aga,
    unsigned dmacon,unsigned bplcon,uint32_t vbr,uint64_t copper){
    if(!hdmi.ready||!aga)return -1;
    if(frf_post_visible_p29 &&
       !__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE)){
        const uint64_t now=bcm2712_cntpct();
        if(now-frf_post_start_p29<bcm2712_cntfrq()*7u)return 0;
        frf_post_visible_p29=0u;
        frf_post_complete_p29=1u;
        frf_post_rect_p29(0u,0u,hdmi.w,hdmi.h,0u,0u,0u);
    }
    frf_p36_plane_t plane={0};
    const int surface=p39_probe_real_rtg(&plane);
    const int picture=p39_native_picture(aga);
    /* Sample a bounded number of source pixels roughly every 8 donor
     * frames. No guest writes and no modification of native presentation.
     * This distinguishes native blank source from renderer-black output. */
    if(((++p66_scan_count)&7u)==0u){
        const frf_p66_pixel_probe_t pix=
            frf_p66_sample_native(aga,800u,286u,800u);
        p66_native_samples=pix.samples;
        p66_native_colored=pix.colored;
        p66_native_varying=pix.varying;
        p66_native_first=pix.first;
        p66_sample_frame=hdmi.frame_count;
    }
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
            const int center=0;
            const unsigned view_w=center?plane.src_w:hdmi.w;
            const unsigned view_h=center?plane.src_h:hdmi.h;
            const unsigned view_x=(hdmi.w-view_w)/2u;
            const unsigned view_y=(hdmi.h-view_h)/2u;
            frf_pi5_p96_cursor_p39_t cursor={0};
            const frf_pi5_p96_cursor_p39_t *cp=NULL;
            if(frf_pi5_p96_cursor_decode_p39(p39_hvs_guest,&original,&cursor)){
                int64_t x=((int64_t)cursor.x-original.x)*view_w/original.w+view_x;
                int64_t y=((int64_t)cursor.y-original.y)*view_h/original.h+view_y;
                /* P62: location follows the scaled RTG desktop, but
                 * pointer glyph retains its native P96 pixel dimensions.
                 * Previously 1366x768->1920x1080 enlarged a 32px arrow
                 * into noninteger-spaced 45px pixels (fuzzy/frayed). */
                /* cursor.dst_w/h intentionally kept in physical pixels. */
                if(x>=0&&y>=0&&x<hdmi.w&&y<hdmi.h&&cursor.dst_w&&cursor.dst_h){
                    cursor.x=(unsigned)x;cursor.y=(unsigned)y;cp=&cursor;
                }
            }
            /* P69: publish a validated source descriptor, not a partial
             * scanline. CPU3 owns all subsequent HDMI writes. P68 remains
             * available until both CPU3 and its private buffers are ready. */
            if(p69_usable()||
                __atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE)){
                if(!__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE)){
                    frf_p64_cancel(&p64_rtg);
                    frf_p64_cancel(&p64_native);
                    p68_invalidate();
                    /* First job must be published before ownership transfer,
                     * so CPU3 cannot paint during CPU2's final work. */
                    if(p69_publish(2u,&original,aga)){
                       __atomic_store_n(&p69_owned,1u,__ATOMIC_RELEASE);
                       __asm__ volatile("sev":::"memory");
                       kprintf("[P69] Core3 becomes sole HDMI writer (RTG)\n");
                    }
                }else{
                    (void)p69_publish(2u,&original,aga);
                }
                if(__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE)){
                    if(__atomic_load_n(&p69_rtg_presented,__ATOMIC_ACQUIRE)){
                        p39_native_owns=0u;
                        frf_p61_commit_rtg(&p61_owner);
                        p64_last_source_w=original.src_w;
                        p64_last_source_h=original.src_h;
                    }
                    return 0;
                }
            }
            /* Always refresh the latest cursor, even if a bulk frame
             * is already in flight. Snapshot pixels/palette once. */
            if(p68_clean){
                frf_p68_pointer_t snapshot={0};
                if(frf_p68_capture(&snapshot,cp,p39_hvs_guest,p39_fetch_row,NULL))
                    frf_p68_publish(&p68_cursor,&snapshot);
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
                 p39_fetch_row,NULL,p68_clean?p68_clean:(volatile uint8_t*)(uintptr_t)hdmi.kva,
                 hdmi.depth/8u,p68_clean?p68_clean_bytes:hdmi.size,hdmi.w,hdmi.h,
                 hdmi.pitch,hdmi.order,p68_clean?NULL:cp,p68_clean?p68_rtg_flush:p64_rtg_flush)){
                /* No expensive pixel conversion or hash on the frame
                 * deadline. CPU2 uses its spare inter-scanline budget.
                 * P96 is officially committed only after full-frame
                 * cursor+cache completion from the CPU2 slice worker. */
                if(center)frf_p67_center(&p64_rtg);
                p66_rtg_start_ticks=bcm2712_cntpct();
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
        ++p66_rtg_absent_frames;
        if(p64_rtg.active)++p66_rtg_aborted_absence;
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
    p68_invalidate();
    p39_native_owns=frf_pi5_p39_native_latch(surface,
                                   choose_native,&p39_rtg_handoff);
    if(__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE)){
        (void)p69_publish(1u,NULL,aga);
        if(__atomic_load_n(&p69_native_presented,__ATOMIC_ACQUIRE) &&
           ((picture&&native)||frf_p65_native_explicit(&p65_switch)))
            frf_p61_commit_native(&p61_owner);
        return 0;
    }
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
#if !FRF_PI5_P70_QUIET_VIDEO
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
#endif /* !P70_QUIET */
#endif
    p81_osd_composite();
    arm_flush_cache(hdmi.kva,
         (uint32_t)((uint64_t)hdmi.pitch*hdmi.h));
    ++hdmi.frame_count;
    return 0;
}
#endif
int stormaga_hdmi_present(const uint32_t *aga){
#ifdef FRF_PI5_PI4_RTG_BACKEND
    if(__atomic_load_n(&p69_owned,__ATOMIC_ACQUIRE))return 0;
#endif
    if(!hdmi.ready||!aga)return -1;
#ifndef FRF_PI5_PI4_RTG_BACKEND
    if(p81_vc5_osd_tick())return 0;
    p132_release();
    if(frf5_menu_is_open() && frf_post_visible_p29){ frf_post_visible_p29=0u; frf_post_complete_p29=1u; }
    if(stormaga_hdmi_rtg_p132() && frf5_menu_is_open())return p130_publish(aga,1);
    if(vc5_hvs_valid){
        const unsigned selected=rd32le(VC5_HVS_GUEST_BASE+vc5_sel_offset)&0xfffu;
        if(vc5_native_list(selected)){
            frf_post_visible_p29=0u;
            frf_post_complete_p29=1u;
            return p130_publish(aga,0);
        }
        if(selected!=vc5_boot_list){
            /* Never paint or capture RTG. The actual 68k driver controls
             * scanout and hardware cursor independently of AGA timing. */
            frf_post_visible_p29=0u;
            frf_post_complete_p29=1u;
            ++vc5_rtg_yields;
            return 0;
        }
    }
#endif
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
#ifndef FRF_PI5_PI4_RTG_BACKEND
    return p130_publish(aga,0);
#else
    const int ok=stormaga_pi5_video_blit((volatile void*)hdmi.kva,
            hdmi.size,hdmi.pitch,hdmi.w,hdmi.h,
            hdmi.depth,hdmi.order,aga);
    if(ok)return ok;
    p81_osd_composite();
    arm_flush_cache(hdmi.kva,(uint32_t)((uint64_t)hdmi.pitch*hdmi.h));
    hdmi.frame_count++;
    return 0;
#endif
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
