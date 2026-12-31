/* SPDX-License-Identifier: GPL-2.0-only
 * Emu68 BCM2712 StormAGA VIRTUAL bus backend.
 * NO FPGA/GPIO PiStorm bus. NO cloned CPU/JIT/allocator.
 * Unsupported 68k MMIO reads return open bus and are counted.
 * Actual 2MiB Chip RAM is mapped through upstream Emu68 MMU.
 */
#include <stdint.h>
#include <stddef.h>
#include "ps_protocol.h"
#include "mmu.h"
#include "support.h"
#include "tlsf.h"
#include "M68k.h"
#include "globals.h"
#include "stormaga_pi5_bus.h"
#include "stormaga_pi5_usb_ingress.h"
#include "stormaga_usb_worker_p31.h"
#include "stormaga_hdmi_pi5.h"
#include "bcm2712_rp1.h"
#include "stormaga_pi5_video_blit.h"
#define FRF_PI5_P70_QUIET_VIDEO 1
#ifdef FRF_PI5_PI4_RTG_BACKEND
#include "frf_pi5_vc4shadow_p36.h"
#endif

#include "stormaga_cia.h"
#include "frf_pi5_mouse_buttons_p33.h"
#include "pi5_hid_pad_guest_p89.h"
#include "frf_pi5_guest_trace_p25.h"
#include "frf_stormaga_blitter_service_v28.h"
#include "boards.h"
#include "stormaga_menu_pi5.h"
#include "frf_kick.h"

#define STORM_CHIP_BYTES UINT32_C(2097152)
#define STORM_PAGE_BYTES UINT32_C(4096)
static frf_stormaga_pi5_bus_t storm_bus;
static frf_stormaga_cia_t storm_cia;
static void *storm_chip_allocation;
#ifdef FRF_PI5_PI4_RTG_BACKEND
/* TLSF-owned, post-move_kernel pages. Guest and CPU2 both access the
 * SAME uncached low-VA mapping. This avoids P36/P37 fixed-PA and
 * incorrectly addressed high-VA DRAM shadow accesses entirely. */
static void *p39_hvs_alloc;
static volatile int p39_hvs_mapped;
static void p39_setup_hvs_shadow(void){
    p39_hvs_mapped=0;
    p39_hvs_alloc=tlsf_malloc(tlsf,FRF_P36_SHADOW_LEN+STORM_PAGE_BYTES);
    if(!p39_hvs_alloc){
        kprintf("[P39] RTG shadow TLSF allocation failed: native fallback\n");
        return;
    }
    uintptr_t v=((uintptr_t)p39_hvs_alloc+STORM_PAGE_BYTES-1u)&
                    ~(uintptr_t)(STORM_PAGE_BYTES-1u);
    /* Write zero before remapping as uncached, then clean the cached alias.
     * No further CPU writes through v after this cache clean. */
    extern void *memset(void*,int,size_t);
    extern void arm_flush_cache(uintptr_t,uint32_t);
    memset((void*)v,0,FRF_P36_SHADOW_LEN);
    arm_flush_cache(v,FRF_P36_SHADOW_LEN);
    for(uintptr_t i=0;i<FRF_P36_SHADOW_LEN;i+=STORM_PAGE_BYTES){
        uintptr_t pa=mmu_virt2phys(v+i);
        if(pa==(uintptr_t)-1 || (pa&(STORM_PAGE_BYTES-1u))){
            kprintf("[P39] RTG shadow physical alias invalid page=%x\n",
                    (unsigned)i);
            return;
        }
    }
    for(uintptr_t i=0;i<FRF_P36_SHADOW_LEN;i+=STORM_PAGE_BYTES){
        uintptr_t pa=mmu_virt2phys(v+i);
        mmu_map(pa,(uintptr_t)FRF_P36_GUEST_HVS_VA+i,STORM_PAGE_BYTES,
            MMU_ACCESS|MMU_ISHARE|MMU_ALLOW_EL0|MMU_ATTR_UNCACHED,0);
        if(mmu_virt2phys((uintptr_t)FRF_P36_GUEST_HVS_VA+i)!=pa){
            kprintf("[P39] RTG shadow guest PA verify failed offset=%x\n",
                    (unsigned)i);
            return;
        }
    }
    __asm__ volatile("dsb ish; tlbi vmalle1is; dsb sy; isb":::"memory");
    /* CPU2 and 68k read/write this *same* uncached guest VA. No
     * 0xffffffb0 DRAM alias, which failed early on P37. */
    p39_hvs_mapped=1;
    extern void stormaga_hdmi_attach_p39(unsigned);
    stormaga_hdmi_attach_p39(1u);
    kprintf("[P39] P96 VC4/VC6 legacy guest F2400000 shadow mapped AFTER relocation (TLSF)\n");
}
#endif

static volatile unsigned storm_ready;
static volatile uint64_t storm_unsupported_reads,storm_unsupported_writes;
static volatile uint64_t storm_lines;
/* P66 sampled only by CHIPSET scheduler CPU2 at ~4Hz. These fields do
 * not gate Emu68, the guest bus, video, or interrupt delivery. A snapshot
 * is valid once the generation advances. */
volatile uint32_t p66_chip_generation;
volatile uint32_t p66_chip_line;
volatile uint32_t p66_chip_frame;
volatile uint32_t p66_cop_pc;
volatile uint32_t p66_cop_wait;
volatile uint32_t p66_cop_start;
volatile uint32_t p66_cop_state;
volatile uint32_t p66_chip_dma;
volatile uint32_t p66_chip_bpl;
volatile uint32_t p66_chip_ena;
volatile uint32_t p66_chip_req;
volatile uint32_t p66_chip_ipl;
volatile uint32_t p66_chip_bplpt0;
volatile uint32_t p66_chip_diwstrt;
volatile uint32_t p66_chip_ddfstrt;
volatile uint64_t p66_chip_timestamp;

/* Records only actual CPU->custom-bus transactions. The scheduler
 * writes CIA IRQs directly to the original AGA core, not these fields. */
static volatile uint32_t storm_last_custom_addr;
static volatile uint32_t storm_last_custom_value;
static volatile uint32_t storm_nonirq_custom_writes;
static volatile uint32_t storm_last_nonirq_addr;
static volatile uint32_t storm_last_nonirq_value;
/* Source: actual guest INTREQ ($DFF09C) ACKs. Readback is sampled only
 * 1 in 128 acknowledgements to avoid slowing down a possible IRQ storm. */
static volatile uint32_t storm_ack_count_v22;
static volatile uint32_t storm_ack_level3_count_v22;
static volatile uint32_t storm_last_ack_v22;
static volatile uint32_t storm_ack_req_before_v22;
static volatile uint32_t storm_ack_req_after_v22;


uint32_t stormaga_chip_bytes_p132=STORM_CHIP_BYTES;                /* what the Amiga has of it */
#define chip_now stormaga_chip_bytes_p132
static uintptr_t storm_chip_first_pa;
volatile unsigned char bus_lock=0;
/* ---- P126 timing, after AGA-STORM's own loop (arm/aga_glue.c) and H6 R72 ---- */
#define P126_CCK_HZ 3546895u        /* PAL colour clock */
#define P132_CCK_NTSC 3579545u
#define P126_CHUNK 8                /* colour clocks per pacing step, about 2.3 us */
static volatile unsigned char p126_lock_v __attribute__((aligned(64)));
static inline void p126_lock(void){ while(__atomic_test_and_set(&p126_lock_v,__ATOMIC_ACQUIRE))__asm__ volatile("yield"); }
static inline void p126_unlock(void){ __atomic_clear(&p126_lock_v,__ATOMIC_RELEASE); }
static inline uint64_t p126_now(void){ uint64_t t; __asm__ volatile("isb; mrs %0,cntpct_el0":"=r"(t)); return t; }
static volatile uint64_t p126_beam_tick;
static volatile uint32_t p126_ticks_cck;    /* 0 until the loop runs */
volatile uint32_t p126_resyncs,p126_blit_late;
/* Bus speed: a chip RAM or custom register longword every 558 ns (1.79 M/s, a real A1200), a CIA access
 * every E clock. Only while WHDLoad-Wrapper settings are active; its database was tuned on such a bus. */
volatile int p126_paced;
volatile int p126_pacing_allowed=1;         /* cmdline.txt: no_bus_pacing */
static uint32_t p126_slot,p126_eclk;
static uint64_t p126_bus_free;
static uint32_t p126_jit_default[3]; static int p126_jit_known;
static void p126_bus(unsigned n,int wr,uint32_t ticks){
    /* P128 (H6 R74): the trap itself has already taken part of this slot; charging it on top made chip RAM
     * slower than a real A1200's. About 150 ns on the A76 (estimated, not measured). */
    uint64_t t=p126_now(); const uint64_t trap=p126_slot/4u;
    if(t<p126_bus_free){ while(p126_now()<p126_bus_free); t=p126_bus_free; }
    else t=t-p126_bus_free>trap?t-trap:p126_bus_free;
    p126_bus_free=t+(uint64_t)ticks*(n>4u?n/4u:1u);
    if(!wr)while(p126_now()<p126_bus_free);
}
static inline void p126_bus_io(uint32_t a,unsigned n,int wr){
    if(!p126_paced)return;
    if(a>=0xdff000u && a<0xe00000u)p126_bus(n,wr,p126_slot);
    else if(a>=0xbf0000u && a<0xc00000u)p126_bus(1u,wr,p126_eclk);
}
volatile int housekeeper_enabled=0;
extern struct M68KState *__m68k_state;
extern uint32_t rom_mapped;
extern uint32_t overlay;

/* CPU0-only bounded MMIO observation, enabled only after P96 native
 * switch. Log returned value, never perform another hardware read. */
/* P90 ARM host shortcuts are independent of guest CIA, JIT, WHDLoad,
 * RTG or whether a PAL scanline is currently due. This is the SOLE
 * consumer of 0xf80/0xf81 mailbox commands, executed on CPU2 even when
 * chipset emulation is temporarily gated for a guest mode switch.
 * CPU1 is the sole producer. Never stall the HID producer. */
volatile uint32_t p90_osd_receipts,p90_reset_receipts,p90_hotkey_ticks;
static uint8_t p90_seen_osd,p90_seen_reset;
static uint8_t p104_seen_aga_osd;
volatile uint32_t p104_aga_osd_receipts,p104_aga_nav_receipts;     /* P81 panel */
static void p90_arm_hotkeys_tick(void){
    if(!frf_usb_p31_started())return;
    volatile pi5_usb_ring_v130_t *ring=frf_usb_p31_ring();
    if(!ring || !pi5_usb_ring_ready_v130(ring))return;
    const uint8_t osd=ring->b[0xf80u];
    const uint8_t reset=ring->b[0xf81u];
    /* P104: independent AGAStorm OSD route, NEVER open the ARM P81 menu
     * for Ctrl+Left Alt+F12. Ring is uncached on BE CPU2 / LE CPU1. */
    const uint8_t agh=ring->b[0xf82u];
    if(agh!=p104_seen_aga_osd){                                    /* Ctrl + left Alt + F12: the same menu */
        const uint8_t count=(uint8_t)(agh-p104_seen_aga_osd);
        p104_seen_aga_osd=agh; p104_aga_osd_receipts+=(uint32_t)count;
        if(count&1u)frf5_menu_toggle();
    }
    ring->b[0xf86u]=0u;                                            /* P132: the worker keeps no keys for a menu, they all come here */
    pi5_usb_ring_barrier_v130();
    const uint8_t odelta=(uint8_t)(osd-p90_seen_osd);
    const uint8_t rdelta=(uint8_t)(reset-p90_seen_reset);
    if(odelta){
        p90_seen_osd=osd;
        p90_osd_receipts+=(uint32_t)odelta;
        /* An even number of consecutive toggles restores initial state.
         * Do not collapse two taps into one toggle as P81 did. */
        if(odelta&1u){
            extern void stormaga_hdmi_osd_toggle_p81(void);
            stormaga_hdmi_osd_toggle_p81();
            extern void stormaga_hdmi_osd_service_p94(void);
            stormaga_hdmi_osd_service_p94();
        }
    }
    if(rdelta){
        p90_seen_reset=reset;
        p90_reset_receipts+=(uint32_t)rdelta;
        kprintf("[P90] LCtrl+LShift+F11: PSCI SYSTEM_RESET\n");
        __asm__ volatile("dsb sy":::"memory");
        register uint64_t fid __asm__("x0")=UINT64_C(0x84000009);
        __asm__ volatile("smc #0":"+r"(fid)::"memory");
        kprintf("[P90] PSCI SYSTEM_RESET returned: %d\n",(int)fid);
    }
    /* Native list 0x200 and RTG 0x100 may not create an ARM-owned
     * framebuffer update for several thousand ticks. Keep the OSD HVS
     * boot-list override fresh, and restore it on close, independently. */
    if((p90_hotkey_ticks&2047u)==0u) {
        extern void stormaga_hdmi_osd_service_p94(void);
        stormaga_hdmi_osd_service_p94();
    }
    ++p90_hotkey_ticks;
}
unsigned p67_native_trace;
uint64_t p67_poll_last,p67_poll_prev;
uint32_t p67_poll_count,p67_poll_changes;
static uint32_t p67_read_result(uint32_t address,unsigned bytes,uint32_t v){
    if(__atomic_load_n(&p67_native_trace,__ATOMIC_RELAXED) &&
       ((address>=0x00bfe000u&&address<0x00c00000u)||
        (address>=0x00bfd000u&&address<0x00bfe000u)||
        (address>=0x00dff000u&&address<0x00e00000u))){
        uint64_t old=__atomic_load_n(&p67_poll_last,__ATOMIC_RELAXED);
        uint32_t tag=(address&0xffffffu)|(bytes<<24u);
        if((uint32_t)(old>>32u)!=tag){
            __atomic_store_n(&p67_poll_prev,old,__ATOMIC_RELAXED);
            __atomic_store_n(&p67_poll_count,1u,__ATOMIC_RELAXED);
            __atomic_store_n(&p67_poll_changes,0u,__ATOMIC_RELAXED);
        }else{
            __atomic_add_fetch(&p67_poll_count,1u,__ATOMIC_RELAXED);
            if((uint32_t)old!=v)__atomic_add_fetch(&p67_poll_changes,1u,__ATOMIC_RELAXED);
        }
        __atomic_store_n(&p67_poll_last,((uint64_t)tag<<32u)|v,__ATOMIC_RELEASE);
    }
    return v;
}
uint64_t stormaga_p67_last_write(void){
    return ((uint64_t)storm_last_nonirq_addr<<32u)|storm_last_nonirq_value;
}
/* P127: USB pads on JOY0DAT, JOY1DAT and POTGOR at any access size. Fire 2 and 3 pull the POT lines low. */
static uint32_t p127_pads(uint32_t a,unsigned n,uint32_t v){
    if(a<0xdff000u || a>=0xe00000u)return v;
    const uint8_t s1=p89_usb_port_state_guest(),s0=p127_usb_port0_state_guest();
    if(!((s1|s0)&128u))return v;
    const uint16_t low=(uint16_t)(((s1&32u)?0x4000u:0u)|((s1&64u)?0x1000u:0u)|((s0&32u)?0x0400u:0u)|((s0&64u)?0x0100u:0u));
    for(unsigned i=0;i<n;i++){
        const uint32_t r=(a+i)&0x1feu; const unsigned odd=(a+i)&1u,sh=8u*(n-1u-i); uint32_t b;
        if(r==0x00cu && (s1&128u))b=p89_joy1_value(s1);
        else if(r==0x00au && (s0&128u))b=p89_joy1_value(s0);
        else if(r==0x016u){ v&=~(uint32_t)(((odd?low:low>>8)&255u)<<sh); continue; }
        else continue;
        b=(odd?b:b>>8)&255u; v=(v&~(UINT32_C(255)<<sh))|(b<<sh);
    }
    return v;
}
/* P127: Paula's serial port. TBE/TSRE and their interrupt behave for every baud rate; at 31250 baud (MIDI) the bytes
 * go to and come from the USB MIDI interface through the page shared with the USB worker. Lock held for all of it. */
static struct { uint64_t shift_end,wrote,rx_next; uint16_t per; uint8_t tbe,hold,rx,midi; } p127_ser={0,0,0,0,1,0,0,0};
static uint64_t p127_bits(unsigned bits){ return (uint64_t)p126_ticks_cck*((uint32_t)(p127_ser.per&0x7fffu)+1u)*bits; }
static void p127_ser_write(uint32_t reg,uint16_t v){
    if(reg==0x032u){
        p127_ser.per=v; const unsigned p=v&0x7fffu; const uint8_t m=p>=108u && p<=118u;       /* 31250 baud, PAL or NTSC */
        volatile uint8_t *q=frf_usb_p127_midi(); if(m && !p127_ser.midi && q)q[0x13]=q[0x12];
        p127_ser.midi=m;
    }else{ p127_ser.hold=(uint8_t)v; p127_ser.tbe=0; p127_ser.wrote=p126_now(); }
}
static uint16_t p127_serdatr(void){
    const uint16_t req=(uint16_t)pi5_aga119_custom_read(&storm_bus.chipset,0x00dff01eu,2);
    const int idle=p127_ser.tbe && p126_now()>=p127_ser.shift_end;
    return (uint16_t)(0x0b00u|((req&0x0800u)?0x4000u:0u)|(p127_ser.tbe?0x2000u:0u)|(idle?0x1000u:0u)|p127_ser.rx);
}
static uint32_t p127_ser_read(uint32_t a,unsigned n,uint32_t v){
    if(a>0xdff019u || a+n<=0xdff018u)return v;
    const uint16_t d=p127_serdatr();
    for(unsigned i=0;i<n;i++)if(((a+i)&0x1feu)==0x018u){ const unsigned sh=8u*(n-1u-i); v=(v&~(UINT32_C(255)<<sh))|((uint32_t)(((a+i)&1u)?d&255u:d>>8)<<sh); }
    return v;
}
static void p127_ser_line(void){                                 /* once per raster line */
    const uint64_t t=p126_now(); volatile uint8_t *q=frf_usb_p127_midi();
    if(!p127_ser.tbe && t>=p127_ser.shift_end && t>=p127_ser.wrote+p127_bits(1u)){
        int go=1;
        if(p127_ser.midi && q && q[0x14]){
            const uint8_t h=q[0x10];
            if((uint8_t)(h+1u)==q[0x11])go=0;                    /* the interface is behind: hold the byte */
            else{ q[0x100u+h]=p127_ser.hold; __asm__ volatile("dsb sy":::"memory"); q[0x10]=(uint8_t)(h+1u); }
        }
        if(go){
            const uint64_t c=p127_bits(10u); p127_ser.shift_end=(t-p127_ser.shift_end<c?p127_ser.shift_end:t)+c; p127_ser.tbe=1;
            pi5_aga119_custom_write(&storm_bus.chipset,0x00dff09cu,2,0x8001u);
        }
    }
    if(q && q[0x13]!=q[0x12]){
        if(!p127_ser.midi)q[0x13]=q[0x12];
        else if(t>=p127_ser.rx_next && !(pi5_aga119_custom_read(&storm_bus.chipset,0x00dff01eu,2)&0x0800u)){
            const uint8_t k=q[0x13]; p127_ser.rx=q[0x200u+k]; q[0x13]=(uint8_t)(k+1u); p127_ser.rx_next=t+p127_bits(10u);
            pi5_aga119_custom_write(&storm_bus.chipset,0x00dff09cu,2,0x8800u);
        }
    }
}
static unsigned int p126_read_locked(uint32_t address,unsigned bytes) {
    uint32_t value=UINT32_C(0xffffffff);
    if(storm_ready){
        /* P33: Amiga CIAA PRA PA6 is the left mouse button (active-low).
         * P32 updated the quadrature counters via genuine RP1 USB HID but
         * CIA-A port read used an unmodified fixed released bit6. The
         * fallback chipset trap below never ran because CIA read succeeds.
         *
         * Preserve floppy status (PA2..5), overlays (PA0 governed by
         * CIA DDR/latch), and all other port input pins. Refresh from
         * actual donated StormAGA mouse state on EVERY guest CIA read,
         * even when no physical DF0 is inserted/selected. */
        frf_pi5_ciaa_refresh_mouse_p33(&storm_bus,&storm_cia);
        /* Amiga joystick port-1 fire is CIAA PRA PA7 active low.
         * Apply at external PIN input before CIA DDR/latch merge. */
        const uint8_t pad_state=p89_usb_port_state_guest();
        if(pad_state&128u){
            /* P94: report both PRESS and RELEASE of joystick fire.
             * P89 asserted PA7 low on press but never restored high;
             * a game could see the button stuck after first press.
             * Do not override a real joystick when USB pad is invalid. */
            if(pad_state&16u)
                storm_cia.ports.inputs_a&=(uint8_t)~0x80u;
            else
                storm_cia.ports.inputs_a|=(uint8_t)0x80u;
        }
        if(p127_usb_port0_state_guest()&16u)storm_cia.ports.inputs_a&=(uint8_t)~0x40u;   /* second pad: fire on the mouse port */
        if(frf_stormaga_cia_read(&storm_cia,address,bytes,&value))
            return p67_read_result(address,bytes,value);
    }
    if(storm_ready && address==UINT32_C(0xbfe001) && bytes==1u) {
        (void)frf_stormaga_pi5_read(&storm_bus,address,bytes,&value);
        return p67_read_result(address,bytes,(value&~1u)|(overlay&1u));
    }
    if(storm_ready && frf_stormaga_pi5_read(&storm_bus,address,bytes,&value))
        return p67_read_result(address,bytes,p127_ser_read(address,bytes,p127_pads(address,bytes,value)));
    storm_unsupported_reads++;
    return bytes==1u?0xffu:bytes==2u?0xffffu:UINT32_C(0xffffffff);
}
static void p126_write_locked(uint32_t address,unsigned bytes,uint32_t value) {
    /* Read only the actual INTREQR latch (side-effect free), NEVER CIA ICR,
     * and only for a sparse subset of guest ACK writes. */
    const int ack_v22=storm_ready && address==UINT32_C(0x00dff09c) &&
        bytes==2u && !(value&UINT32_C(0x8000)) && (value&UINT32_C(0x7fff));
    const int sample_ack_v22=ack_v22 && ((storm_ack_count_v22&127u)==0u);
    const uint32_t ack_before_v22=sample_ack_v22 ?
        pi5_aga119_custom_read(&storm_bus.chipset,UINT32_C(0x00dff01e),2):0u;
    if(storm_ready && frf_stormaga_cia_write(&storm_cia,address,bytes,value)) {
        const unsigned next=(unsigned)storm_cia.ports.rom_overlay;
        if(next!=overlay){
            extern int stormaga_map_overlay(unsigned);
            if(!stormaga_map_overlay(next)){
                storm_unsupported_writes++;
                return;
            }
        }
        if(address==0x00bfd100u && bytes==1u)
            pi5_aga119_ciab_prb(&storm_bus.chipset,(uint8_t)value);
        return;
    }
    /* P93: Interpret only recognised Pi4 AGABoot VIDEO control words.
     * $8000/$8001 RTG SetSwitch MUST continue through original donor.
     * Only 16-bit writes to the exact reserved $DFF1F2 register qualify. */
    if(storm_ready && address==UINT32_C(0x00dff1f2) && bytes==2u &&
        stormaga_pi5_agaboot_write((uint16_t)value))return;
    if(storm_ready && bytes==2u && (address==0xdff030u || address==0xdff032u))p127_ser_write(address&0x1feu,(uint16_t)value);
    else if(storm_ready && bytes==4u && address==0xdff030u){ p127_ser_write(0x032u,(uint16_t)value); p127_ser_write(0x030u,(uint16_t)(value>>16)); }
    if(storm_ready && frf_stormaga_pi5_write(&storm_bus,address,bytes,value)){
        if(ack_v22) {
            ++storm_ack_count_v22;
            if(value&UINT32_C(0x0070))++storm_ack_level3_count_v22;
            storm_last_ack_v22=value;
            if(sample_ack_v22) {
                storm_ack_req_before_v22=ack_before_v22;
                storm_ack_req_after_v22=pi5_aga119_custom_read(
                    &storm_bus.chipset,UINT32_C(0x00dff01e),2);
            }
        }
        if(address>=UINT32_C(0x00dff000) && address<UINT32_C(0x00e00000)) {
            storm_last_custom_addr=address;
            storm_last_custom_value=value;
            /* IRQ-ack at DFF09C produces most writes at idle.
             * Count all other guest custom register writes separately
             * to detect genuinely advancing display/boot setup. */
            if((address&UINT32_C(0x1fe))!=UINT32_C(0x09c)) {
                storm_nonirq_custom_writes++;
                storm_last_nonirq_addr=address;
                storm_last_nonirq_value=value;
            }
        }
        return;
    }
    storm_unsupported_writes++;
}
/* Call with the lock held: a level computed before the 68k's acknowledge must never be stored after it. */
static void p126_publish_ipl(void){
    if(!__m68k_state)return;
    unsigned l=(unsigned)frf_stormaga_pi5_ipl(&storm_bus); if(l>7u)l=7u;
    if(__atomic_load_n(&__m68k_state->INTF.IPL,__ATOMIC_RELAXED)!=l){
        __atomic_store_n(&__m68k_state->INTF.IPL,(uint8_t)l,__ATOMIC_RELAXED);
        __asm__ volatile("dsb ish; sev":::"memory");
    }
}
static unsigned int sw_read(uint32_t a,unsigned n){
    if(p126_paced && a<chip_now && n<=chip_now-a){
        const uint8_t *p=storm_bus.chip_ram+a;
        p126_bus(n,0,p126_slot);
        return n==1u?*p:n==2u?*(const volatile uint16_t*)p:*(const volatile uint32_t*)p;
    }
    p126_bus_io(a,n,0);
    /* VPOSR/VHPOSR: most of what a demo reads. No lock, and never more than one pacing step ahead of the
     * chipset, so nothing is drawn into a line the program believes is already on screen. */
    if(storm_ready && a>=0xdff000u && a<0xe00000u && aga_is_beam_reg(a) && (n==2u||n==1u||(n==4u&&(a&0x1feu)==4u))){
        const uint32_t tpc=p126_ticks_cck; const uint64_t base=p126_beam_tick; uint64_t add=0;
        const uint32_t bw=aga_beam_word(storm_bus.chipset.core);
        if(tpc){ const uint64_t t=p126_now(); if(t>base)add=(t-base)/tpc; if(add>P126_CHUNK)add=P126_CHUNK; }
        return aga_beam_value(storm_bus.chipset.core,bw,a,(int)n,(uint32_t)add,1);
    }
    if(n==2u && (a==0xdff01cu || a==0xdff01eu))return p126_read_locked(a,n);   /* INTENAR INTREQR: one word */
    p126_lock(); const unsigned int v=p126_read_locked(a,n); p126_unlock();
    return v;
}
static void sw_write(uint32_t a,unsigned n,uint32_t v){
    if(p126_paced && a<chip_now && n<=chip_now-a){
        uint8_t *p=storm_bus.chip_ram+a;
        p126_bus(n,1,p126_slot);
        if(n==1u)*p=(uint8_t)v; else if(n==2u)*(volatile uint16_t*)p=(uint16_t)v; else *(volatile uint32_t*)p=v;
        return;
    }
    p126_bus_io(a,n,1);
    if(a==0xdff1f2u && n==2u && (uint16_t)v==FRF_STRAP_WORD){ frf5_strap(); return; }     /* P132: may take until the menu is closed */
    /* EmuControl BW: a write to the blitter registers waits for the running blit. Outside the lock, the
     * chipset core needs it to finish the blit; never longer than one frame. */
    if(storm_ready && a<0xdff076u && a+n>0xdff040u && __m68k_state &&
       (__m68k_state->JIT_CONTROL2&JC2F_BLITWAIT)){
        const uint64_t e=p126_now()+(uint64_t)p126_ticks_cck*227u*313u; uint32_t x=0;
        while(frf_stormaga_pi5_read(&storm_bus,0xdff002u,2,&x) && (x&0x4240u)==0x4240u){
            if(p126_now()>=e){ ++p126_blit_late; break; }
            __asm__ volatile("yield");
        }
    }
    p126_lock(); p126_write_locked(a,n,v);
    /* P127, H6 R76: a CIA holds its /IRQ until its ICR is read, so Paula latches PORTS/EXTER again the moment a
     * program clears them first. Once a line was too late for a fast CPU (Jesus on E's ran at half speed). */
    if(storm_ready && a<=0xdff09du && a+n>0xdff09cu)
        for(unsigned c=0;c<2u;c++)
            if(__atomic_load_n(&storm_cia.timer[c].icr_pending,__ATOMIC_ACQUIRE)&__atomic_load_n(&storm_cia.timer[c].icr_mask,__ATOMIC_ACQUIRE)&0x1fu)
                pi5_aga119_custom_write(&storm_bus.chipset,0x00dff09cu,2,c?0xa000u:0x8008u);
    if(storm_ready && a<0xdff09eu && a+n>0xdff09au)p126_publish_ipl();      /* INTENA, INTREQ: at once */
    p126_unlock();
}
static unsigned int sw_read8(unsigned int a){return sw_read(a,1);}
static unsigned int sw_read16(unsigned int a){return sw_read(a,2);}
static unsigned int sw_read32(unsigned int a){return sw_read(a,4);}
static uint64_t sw_read64(unsigned int a){
    return ((uint64_t)sw_read32(a)<<32)|sw_read32(a+4u);
}
static uint128_t sw_read128(unsigned int a){
    uint128_t v={sw_read64(a),sw_read64(a+8u)}; return v;
}
static void sw_write8(unsigned int a,unsigned int v){sw_write(a,1,v);}
static void sw_write16(unsigned int a,unsigned int v){sw_write(a,2,v);}
static void sw_write32(unsigned int a,unsigned int v){sw_write(a,4,v);}
static void sw_write64(unsigned int a,uint64_t v){
    sw_write32(a,(uint32_t)(v>>32));sw_write32(a+4u,(uint32_t)v);
}
static void sw_write128(unsigned int a,uint128_t v){
    sw_write64(a,v.hi);sw_write64(a+8u,v.lo);
}

/* Export exactly the proven PiStorm protocol callback ABI. */
unsigned int (*ps_read_8)(unsigned int)=sw_read8;
unsigned int (*ps_read_16)(unsigned int)=sw_read16;
unsigned int (*ps_read_32)(unsigned int)=sw_read32;
uint64_t (*ps_read_64)(unsigned int)=sw_read64;
uint128_t (*ps_read_128)(unsigned int)=sw_read128;
void (*ps_write_8)(unsigned int,unsigned int)=sw_write8;
void (*ps_write_16)(unsigned int,unsigned int)=sw_write16;
void (*ps_write_32)(unsigned int,unsigned int)=sw_write32;
void (*ps_write_64)(unsigned int,uint64_t)=sw_write64;
void (*ps_write_128)(unsigned int,uint128_t)=sw_write128;
unsigned int (*ps_read_8_int)(unsigned int)=sw_read8;
unsigned int (*ps_read_16_int)(unsigned int)=sw_read16;
unsigned int (*ps_read_32_int)(unsigned int)=sw_read32;
void (*ps_write_8_int)(unsigned int,unsigned int)=sw_write8;
void (*ps_write_16_int)(unsigned int,unsigned int)=sw_write16;
void (*ps_write_32_int)(unsigned int,unsigned int)=sw_write32;

uint8_t pistorm_get_model(void){return PISTORM_MODEL_32;}

/* P23: CPU0 source of truth. Synchronously reflects Paula/CIA effective
 * IPL after every chipset write/ACK through original AGA update hook.
 * Does NOT read-and-clear any CIA register or change JIT memory mapping. */
unsigned stormaga_live_ipl_v23(void) {
    if(!storm_ready)return 0u;
    const int v=frf_stormaga_pi5_ipl(&storm_bus);
    return (unsigned)(v<0?0:v>7?7:v);
}


/* Allocate backing memory through upstream TLSF. Alias each validated
 * physical 4K page into the 68k low 2MiB. No artificial fast RAM cap.
 * Do NOT use physical address 0x0 as Chip RAM on the Pi 5; BL31 lives
 * there and is protected by upstream platform code. */
void ps_setup_protocol(void) {
    storm_ready=0;
    storm_chip_allocation=tlsf_malloc(tlsf,STORM_CHIP_BYTES+STORM_PAGE_BYTES);
    if(!storm_chip_allocation){
        kprintf("[STORMAGA] FATAL: no 2MiB chipset allocation\\n");return;
    }
    uintptr_t v=((uintptr_t)storm_chip_allocation+4095u)&~(uintptr_t)4095u;
    uint8_t *chip=(uint8_t*)v;
    for(uintptr_t i=0;i<STORM_CHIP_BYTES;i+=STORM_PAGE_BYTES) {
        uintptr_t pa=mmu_virt2phys(v+i);
        if(pa==(uintptr_t)-1 || (pa&4095u)){
            kprintf("[STORMAGA] FATAL: invalid guest Chip backing at %x\\n",(unsigned)i);
            return;
        }
    }
    /* Original Amiga cold-boot Chip RAM has defined blank backing;
     * use upstream freestanding memset, not an independent heap. */
    extern void *memset(void*,int,size_t);
    memset(chip,0,STORM_CHIP_BYTES);
    if(frf_stormaga_pi5_init(&storm_bus,chip,STORM_CHIP_BYTES,0,1)){
        kprintf("[STORMAGA] FATAL: real AGA core init failed\\n");return;
    }
    for(uintptr_t i=0;i<STORM_CHIP_BYTES;i+=STORM_PAGE_BYTES) {
        uintptr_t pa=mmu_virt2phys(v+i);
        if(i==0u)storm_chip_first_pa=pa;
        mmu_map(pa,i,STORM_PAGE_BYTES,
                MMU_ACCESS|MMU_ISHARE|MMU_ALLOW_EL0|MMU_ATTR_CACHED,0);
        /* Relocation contract: guest and chipset VA must resolve to
         * identical PA for every page, not merely the first 4KiB. */
        const uintptr_t guest_pa=mmu_virt2phys(i);
        const uintptr_t chipset_pa=mmu_virt2phys(v+i);
        if(guest_pa!=pa || chipset_pa!=pa) {
            kprintf("[STORMAGA] FATAL: Chip PA alias mismatch offset=%x guest=%p chip=%p expected=%p\n",
                    (unsigned)i,(void*)guest_pa,(void*)chipset_pa,(void*)pa);
            return;
        }
    }
    frf_stormaga_cia_reset(&storm_cia);
#ifdef FRF_PI5_PI4_RTG_BACKEND
    p39_setup_hvs_shadow();
#endif
    storm_ready=1;
    const int video_status=stormaga_hdmi_init();
    if(video_status==0) {
#ifdef FRF_PI5_PI4_RTG_BACKEND
        extern void stormaga_hdmi_p75_hvs_readonly(void);
        stormaga_hdmi_p75_hvs_readonly();
        extern void stormaga_hdmi_prepare_p68(void);
        stormaga_hdmi_prepare_p68();
        extern void stormaga_hdmi_p69_prepare(void);
        stormaga_hdmi_p69_prepare();
#endif
        stormaga_hdmi_boot_marker();
        /* P21: stage 3 now means all 512 Chip pages verified,
         * aliased via upstream Emu68 MMU and chipset initialised. */
        stormaga_hdmi_progress(3u);
    }
    else kprintf("[STORMAGA] HDMI mailbox unavailable (%d), UART active\n",video_status);
#ifndef FRF_PI5_PI4_RTG_BACKEND
    if(video_status==0){
        extern void stormaga_hdmi_audio_prepare(void);
        stormaga_hdmi_audio_prepare();
    }
#endif
    kprintf("[STORMAGA] 2MiB Chip RAM and AGA renderer ready\n");
    /* Start original LE RP1/xHCI mouse host on independently reserved
     * CPU1. PSCI is nonblocking; failure leaves RDB boot unaffected. */
    const int usb_rc_p31=frf_usb_p31_launch();
    kprintf("[STORMAGA USB P31] independent LE CPU1 PSCI rc=%d\n",
            usb_rc_p31);
    volatile pi5_usb_ring_v130_t *boot_ring=frf_usb_p31_ring();
    stormaga_hdmi_usb_p32((uint32_t)usb_rc_p31,
             boot_ring?boot_ring->b[9]:0u,
             boot_ring?boot_ring->b[13]:0u,
             boot_ring?(unsigned)pi5_usb_ring_ready_v130(boot_ring):0u);


}
/* Proven PiStorm BCM2712 reset initialises the guest Zorro board chain
 * BEFORE 68k boots. Without this, vectors.c MMIO AutoConfig reads from
 * $E80000 dereference a null 'board' pointer and abort as soon as
 * Kickstart scans expansions. Do not touch the upstream guest CPU/JIT. */
extern const void *__boards_start;
extern struct ExpansionBoard **board;
extern int board_idx;
extern void bcm2712_reset_int_shadow(void);
void ps_reset_state_machine(void){
    board=(struct ExpansionBoard **)&__boards_start;
    board_idx=0;
    overlay=1u;
    bcm2712_reset_int_shadow();
    kprintf("[STORMAGA] Emu68 Zorro AutoConfig chain initialised (board=%p, index=%d)\n",
            (void*)board,board_idx);
}
/* P27: map the *actual main Kickstart* into low 512K while overlay is on.
 * The upstream 1MiB initramfs layout is:
 *   input[0..512K) -> $E00000 and $F00000: extended CaffeineOS ROM.
 *   input[512K..1MiB) -> $F80000: main Kickstart / reset vectors.
 * Prior P26 mapped $E00000 into the guest reset window, correct ONLY
 * for the 512K ROM layout where upstream creates an E0 mirror of F8.
 * Always use $F80000 as overlay source (works for 512K and 1MiB ROM).
 * Physical ChipRAM page identities and native Emu68 JIT remain unchanged.
 */
int stormaga_map_overlay(unsigned on) {
    if(!storm_ready || !rom_mapped || !storm_bus.chip_ram) {
        kprintf("[STORMAGA OVL] unavailable: ready=%u rom=%u chip=%p\n",
                storm_ready,rom_mapped,storm_bus.chip_ram);
        return 0;
    }
    /* Both low-memory states require the first 512 KiB to be backed.
     * Prevalidate the ENTIRE source BEFORE any mmu_map side effect. */
    const uintptr_t rom_base=UINT32_C(0x00f80000);
    const uintptr_t bytes=UINT32_C(0x00080000);
    for(uintptr_t i=0;i<bytes;i+=STORM_PAGE_BYTES){
        const uintptr_t src=on?(rom_base+i):
                            ((uintptr_t)storm_bus.chip_ram+i);
        const uintptr_t pa=mmu_virt2phys(src);
        if(pa==(uintptr_t)-1 || (pa&(STORM_PAGE_BYTES-1u))) {
            kprintf("[STORMAGA OVL] invalid upstream %s page: va=%p pa=%p\n",
                    on?"ROM":"Chip",(void *)src,(void *)pa);
            return 0;
        }
    }
    /* Only switch guest low addresses. Do NOT remap/reallocate the
     * already-loaded native Kickstart at $F80000 or the upstream TLSF.
     * 4 KiB mapping avoids assuming a contiguous DMA/allocator region. */
    for(uintptr_t i=0;i<bytes;i+=STORM_PAGE_BYTES){
        const uintptr_t src=on?(rom_base+i):
                            ((uintptr_t)storm_bus.chip_ram+i);
        const uintptr_t pa=mmu_virt2phys(src);
        mmu_map(pa,i,STORM_PAGE_BYTES,
                MMU_ACCESS|MMU_ISHARE|MMU_ALLOW_EL0|
                (on?MMU_READ_ONLY:0u)|MMU_ATTR_CACHED,0);
    }
    overlay=on?1u:0u;
    __asm__ volatile("dsb ish; tlbi VMALLE1IS; dsb sy; isb"
                     :::"memory");
    if(on) {
        const volatile uint32_t *vec=(const volatile uint32_t *)
            (UINT64_C(0xffffff9000000000)+rom_base);
        kprintf("[STORMAGA OVL] main Kickstart $F80000 mapped at low OVL: SSP=%08x PC=%08x\n",
                vec[0],vec[1]);
    }
    return 1;
}

/* The 68k's low 2 MB: mapped and cached (fast), or trapped and paced. The chipset has its own view. */
static void p126_chip_view(int paced){
    extern void mmu_unmap(uintptr_t,uintptr_t);
    if(paced)mmu_unmap(0,STORM_CHIP_BYTES);
    else for(uintptr_t i=0;i<chip_now;i+=STORM_PAGE_BYTES)
        mmu_map(mmu_virt2phys((uintptr_t)storm_bus.chip_ram+i),i,STORM_PAGE_BYTES,
                MMU_ACCESS|MMU_ISHARE|MMU_ALLOW_EL0|MMU_ATTR_CACHED,0);
    __asm__ volatile("dsb ish; tlbi VMALLE1IS; dsb sy; isb":::"memory");
}
/* where the code fetch finds chip RAM (or the ROM overlay) now, whether or not the 68k's view is mapped */
const uint8_t *stormaga_code_ptr(uint32_t a){
    return p126_paced && !overlay && a<chip_now?(const uint8_t*)storm_bus.chip_ram+a:(const uint8_t*)(uintptr_t)a;
}
void stormaga_jit_defaults_p126(struct M68KState *c){
    if(p126_jit_known)return;
    p126_jit_default[0]=c->JIT_CONTROL; p126_jit_default[1]=c->JIT_CONTROL2;
    p126_jit_default[2]=c->JIT_SOFTFLUSH_THRESH; p126_jit_known=1;
}
/* BW or SC on, or a small ICNT (1..15); the wrapper undoes all of them at the end */
static int p126_wanted(void){
    const struct M68KState *c=__m68k_state;
    if(!c || !p126_jit_known || !storm_ready || !p126_slot || overlay || !p126_pacing_allowed)return 0;
    const uint32_t n=(c->JIT_CONTROL>>JCCB_INSN_DEPTH)&JCCB_INSN_DEPTH_MASK;
    const uint32_t d=(p126_jit_default[0]>>JCCB_INSN_DEPTH)&JCCB_INSN_DEPTH_MASK;
    return (((c->JIT_CONTROL2&~p126_jit_default[1])&(JC2F_BLITWAIT|JC2F_CHIP_SLOWDOWN))!=0u) ||
        (n && n<16u && n!=d);
}
int stormaga_pace_change_p126(void){ return !!p126_wanted()!=p126_paced; }
void stormaga_pace_apply_p126(void){
    const int w=!!p126_wanted();
    if(w!=p126_paced){ p126_paced=w; p126_chip_view(w); }
}
int stormaga_prepare_reset_overlay(void){
    /* a game left by reset never gets to undo its EmuControl settings */
    if(p126_jit_known && __m68k_state){
        __m68k_state->JIT_CONTROL=p126_jit_default[0]; __m68k_state->JIT_CONTROL2=p126_jit_default[1];
        __m68k_state->JIT_SOFTFLUSH_THRESH=p126_jit_default[2];
    }
    if(p126_paced){ p126_paced=0; p126_chip_view(0); }
    return stormaga_map_overlay(1u);
}
void ps_pulse_reset(void){
    ps_reset_state_machine();
    (void)stormaga_prepare_reset_overlay();
}
void ps_send_reset(void){ps_pulse_reset();}
unsigned int ps_read_status_reg(void){return 0;}
void ps_write_status_reg(unsigned int value){(void)value;}
unsigned int ps_get_ipl_zero(void){return (unsigned)(frf_stormaga_pi5_ipl(&storm_bus)==0);}
void ps_memtest(unsigned int size){(void)size;}
void ps_buptest(unsigned int size,unsigned int iters){(void)size;(void)iters;}
extern void stormaga_fan_tick(void);
volatile uint32_t p62_late_peak;
volatile uint32_t p62_late_over3;
volatile uint32_t p62_capped_frames;
extern volatile uint32_t frf_guest_pc_boundary_v21;
extern volatile uint32_t frf_cpu_block_sample_seq_v21;
extern volatile frf_trace_p25_t frf_guest_trace_p25;
extern volatile uint32_t frf_p25_exceptions;
extern volatile uint32_t frf_p25_ex_vector_address;
extern volatile uint32_t frf_p25_ex_guest_pc;
extern volatile uint32_t frf_p25_ex_handler;
extern volatile uint32_t frf_irq_entry_seq_v21;
extern volatile uint32_t frf_ipl_stale_high_v23;
extern volatile uint32_t frf_ipl_stale_low_v23;
extern volatile uint32_t frf_irq_last_level_v21;
extern volatile uint32_t frf_irq_level2_v22;
extern volatile uint32_t frf_irq_level3_v22;
extern volatile uint32_t frf_irq_level6_v22;
extern volatile uint32_t frf_irq_last_pc_v22;
extern volatile uint32_t frf_irq_last_mask_v22;
/* P75 real-input-only transport telemetry. Never infer cursor latency
 * from software HDMI paint time. This counts actual RP1 xHCI mouse-ring
 * packets and CIA-key handshakes independently of RTG presentation.
 * No continuous serial writer, polling log or fake input injection. */
volatile uint32_t p75_mouse_reports_to_aga;
volatile uint32_t p75_amiga_key_packets;
volatile uint32_t p75_usb_mouse_ring_full;
volatile uint32_t p75_usb_mouse_bad;
volatile uint32_t p75_keyboard_backlog;
volatile uint32_t p75_mouse_backlog;
/* P132: the menu sees every key first, also when the Amiga takes none any more (paused, or crashed with the
 * keyboard's handshake open): keys for the Amiga wait in a queue of their own. */
static uint8_t p132_wait[64]; static unsigned p132_first,p132_n;
static int frf_usb_p31_accept_key(void *ctx,uint8_t raw){
    (void)ctx;
    if(frf5_key(raw))return 1;
    if(p132_n==64u)p132_n=0u;                       /* nobody has read them for long */
    p132_wait[(p132_first+p132_n++)&63u]=raw;
    return 1;
}
static void p132_keys_to_cia(void){
    if(p132_n && frf_stormaga_cia_usb_key(&storm_cia,p132_wait[p132_first])){ p132_first=(p132_first+1u)&63u; --p132_n; }
}
static void p132_input(void){                       /* CPU2 */
    volatile pi5_usb_ring_v130_t *ring=frf_usb_p31_ring();
    if(!frf_usb_p31_started() || !ring || !pi5_usb_ring_ready_v130(ring))return;
    unsigned m=0,k=0;
    for(;m<PI5_USB_RING_MAX_CONSUME;m++){
        pi5_usb_mouse_v130_t e={0}; const int rc=pi5_usb_ring_take_v130(ring,&e);
        if(!rc)break;
        if(rc<0)continue;
        if(frf5_mouse(e.dx,e.dy,e.buttons))e.dx=e.dy=0,e.buttons=0;
        const uint8_t u[4]={e.buttons,(uint8_t)e.dx,(uint8_t)e.dy,(uint8_t)e.wheel};
        p126_lock(); (void)frf_stormaga_pi5_usb_mouse(&storm_bus,u,4u); p126_unlock();
    }
    const int n=frf_stormaga_pi5_usb_drain_keys(ring,frf_usb_p31_accept_key,&storm_cia,16u); if(n>0)k=(unsigned)n;
    if(p132_n){ p126_lock(); p132_keys_to_cia(); p126_unlock(); }
    if(m)__atomic_add_fetch(&p75_mouse_reports_to_aga,m,__ATOMIC_RELAXED);
    if(k)__atomic_add_fetch(&p75_amiga_key_packets,k,__ATOMIC_RELAXED);
}
/* ---- P132: for the menu (stormaga_menu_pi5.c) */
static volatile int p132_ntsc;
void stormaga_kick68_p132(void){
    if(!__m68k_state)return;
    __atomic_store_n(&__m68k_state->INTF.RESET,(uint8_t)1u,__ATOMIC_RELEASE); __asm__ volatile("dsb ish; sev":::"memory");
}
int stormaga_is_ntsc_p132(void){ return p132_ntsc; }
uint8_t *stormaga_chip_p132(void){ return storm_ready?storm_bus.chip_ram:NULL; }
int stormaga_disk_insert_p132(int d,const uint8_t *adf,uint32_t size){
    p126_lock(); const int rc=pi5_aga119_insert_adf(&storm_bus.chipset,d,adf,size,1); p126_unlock(); return rc;
}
void stormaga_disk_eject_p132(int d){ p126_lock(); aga_disk_eject(storm_bus.chipset.core,d); p126_unlock(); }
int stormaga_disk_state_p132(int d){
    if(!storm_ready || d<0 || d>1)return 0;
    uint32_t size=0; int dirty=0; p126_lock();
    const int in=aga_disk_inserted(storm_bus.chipset.core,d); if(in)(void)aga_disk_image(storm_bus.chipset.core,d,&size,&dirty);
    p126_unlock(); return (in?1:0)|(dirty?2:0);
}
void stormaga_gamma_p132(int g){ p126_lock(); aga_set_gamma(storm_bus.chipset.core,g); p126_unlock(); }
/* The 68k's core, on its way through a reset: the chips start again, with what the menu chose. */
int stormaga_set_machine_p132(int chipset,int ntsc,uint32_t chip){
    extern void mmu_unmap(uintptr_t,uintptr_t); extern void aga_set_machine(aga_t*,int),aga_set_chip_size(aga_t*,uint32_t);
    extern volatile uint32_t stormaga_cia_frame_lines;
    if(!storm_ready)return 0;
    aga_t *const core=storm_bus.chipset.core;
    p126_lock();
    aga_set_machine(core,chipset); aga_set_ntsc(core,ntsc); aga_set_chip_size(core,chip);
    aga_reset(core); storm_bus.chipset.ipl=0;
    const uint8_t prb=0xffu; storm_bus.chipset.ciab_prb=prb; aga_disk_cia_prb(core,prb);
    frf_stormaga_cia_reset(&storm_cia); stormaga_cia_frame_lines=ntsc?262u:312u; p132_ntsc=ntsc; p132_n=0u;
    storm_bus.chip_size=chip; storm_bus.chipset.chip_bytes=chip;
    p126_unlock();
    if(chip!=chip_now){ chip_now=chip; mmu_unmap(0,STORM_CHIP_BYTES); p126_chip_view(0); }
    kprintf("[MACHINE] chipset %d, %s, chip RAM %u KB\n",chipset,ntsc?"NTSC":"PAL",(unsigned)(chip>>10));
    return 1;
}
/* P137: disp_intr@7c502000, bit 2: end of a frame of the first display channel (VideoCore.card 2.x, vblank.c) */
#define VBG_REG(o) ((uintptr_t)BCM2712_PA_TO_KVA(UINT64_C(0x107c502000))+(o))
static int vbg_on(void){ return !(LE32(*(volatile uint32_t*)VBG_REG(0x0cu))&4u); }
static void vbg_off(void){ *(volatile uint32_t*)VBG_REG(0x10u)=LE32(4u); *(volatile uint32_t*)VBG_REG(0x08u)=LE32(4u); }
static void vbg_set(void){ *(volatile uint32_t*)VBG_REG(0x14u)=LE32(4u); }
#include "frf_vblank_guard.h"
uint16_t stormaga_intena_p136(void){ return storm_ready?(uint16_t)pi5_aga119_custom_read(&storm_bus.chipset,0x00dff01cu,2):0u; }
/* P136: HDMI sound and picture belong to one core at a time: 3, or 2 while core 3 is the PowerPC's. Only the one that has
 * them hands them over: core 3 gives them away and asks for them back, core 2 returns them between two steps. */
static volatile uint32_t media_core=3u,media_back;
extern int stormaga_hdmi_audio_step(unsigned max),stormaga_hdmi_p130_slice(void),stormaga_hdmi_p136_part(void);
void stormaga_media_core3(void){                /* core 3, again and again */
    if(__atomic_load_n(&media_core,__ATOMIC_ACQUIRE)!=3u){ __atomic_store_n(&media_back,1u,__ATOMIC_RELEASE); __asm__ volatile("yield"); return; }
    if(stormaga_hdmi_audio_step(1u))return;
    if(!stormaga_hdmi_p130_slice())__asm__ volatile("yield");
}
void stormaga_media_leave3(void){               /* core 3, before it runs PowerPC code */
    __atomic_store_n(&media_back,0u,__ATOMIC_RELEASE);
    if(__atomic_load_n(&media_core,__ATOMIC_ACQUIRE)==3u)__atomic_store_n(&media_core,2u,__ATOMIC_RELEASE);
}
volatile uint32_t p136_step_us;                 /* the longest step of the picture on core 2, for the menu */
static inline int media_core2(uint64_t now,uint64_t next,uint64_t freq){       /* 1: some time has passed */
    static uint64_t sound_at,pic_at;
    if(__atomic_load_n(&media_core,__ATOMIC_ACQUIRE)!=2u)return 0;
    if(__atomic_load_n(&media_back,__ATOMIC_ACQUIRE)){
        __atomic_store_n(&media_back,0u,__ATOMIC_RELEASE); __atomic_store_n(&media_core,3u,__ATOMIC_RELEASE); return 0; }
    int did=0;
    if(now-sound_at>freq/50000u){ sound_at=now; (void)stormaga_hdmi_audio_step(32u); did=1; }       /* 20 us: two samples */
    /* the picture when the chipset is ahead of time; if it never is, a step every 100 us all the same */
    if((int64_t)(next-now)>0 || now-pic_at>freq/10000u){
        pic_at=now;
        if(stormaga_hdmi_p136_part()){
            const uint32_t us=(uint32_t)((p126_now()-now)*1000000u/freq); did=1;
            if(us>p136_step_us)p136_step_us=us;
        }
    }
    return did;
}
void ps_housekeeper(void){
    /* Stage 7 proves PSCI brought CPU2 into the scheduler. */
    stormaga_hdmi_progress(7u);
    /* Core2 scheduler: virtual PAL 50Hz x312 lines. The USB producer
     * is separate and NOT started until coherent DMA pool reservation. */
    uint64_t freq=0;
    __asm__ volatile("mrs %0,cntfrq_el0":"=r"(freq));
    if(!freq)freq=UINT64_C(54000000);
    const uint64_t ticks_per_line=freq/(50u*312u);
    uint64_t cck_fp=(freq<<32)/P126_CCK_HZ, chunk_fp=cck_fp*P126_CHUNK; int rate_ntsc=0; uint64_t menu_at=0,still_at=0;
    const uint64_t blit_min=freq/110000u;       /* 9 us: time to arm a wait after BLTSIZE */
    uint64_t next_fp=0,chunk_at=0,blit_due=0,hot_at=0; uint32_t blit_n=0,line_cck=0;
    p126_slot=(uint32_t)(freq/1791000u); p126_eclk=(uint32_t)(freq/709379u);
    const uint64_t fan_period=freq*2u;
    uint64_t last_fan_tick=0;
    uint32_t last_frame=0u;
    unsigned scheduler_started=0u;
    uint64_t next=0;
    __asm__ volatile("mrs %0,cntpct_el0":"=r"(next));
    for(;;){
        uint64_t now=0;
        __asm__ volatile("mrs %0,cntpct_el0":"=r"(now));
        { static uint64_t vbg_at; if(now-vbg_at>freq/4000u && storm_ready && storm_bus.chip_ram){ vbg_at=now; vbg_service(*(volatile uint32_t*)(storm_bus.chip_ram+4)); } }
        { extern void stormaga_hdmi_watch_p138(uint64_t,uint64_t); stormaga_hdmi_watch_p138(now,freq); }                /* does HDMI keep its mode? */
        if(media_core2(now,next,freq))__asm__ volatile("mrs %0,cntpct_el0":"=r"(now));
        if(now-last_fan_tick>=fan_period){
            last_fan_tick=now;
            stormaga_fan_tick();
        }
        /* Run before the housekeeper gate and PAL deadlines: WHDLoad
         * can own CIA interrupts and temporarily change native video,
         * but cannot disable an ARM-level OSD/reset shortcut. */
        if((int64_t)(next-now)>(int64_t)(freq/1000000u) || now-hot_at>freq/2000u || !housekeeper_enabled){
            hot_at=now; p90_arm_hotkeys_tick(); }
        if(now-menu_at>(frf5_busy()?freq/20000u:freq/200u)){ menu_at=now; frf5_service(); }        /* P133: closed, a look every 5 ms */
        if(frf_paused && housekeeper_enabled && storm_ready){
            /* the chipset stands still, its last picture stays; keys and mouse go on */
            next=now; next_fp=0; chunk_at=0; blit_due=0;
            if(now-still_at>freq/50u){
                still_at=now; p132_input();
                const uint32_t *fb=pi5_aga119_framebuffer(&storm_bus.chipset); if(fb)stormaga_hdmi_present(fb);
            }
            __asm__ volatile("yield");
            continue;
        }
        if(p132_ntsc!=rate_ntsc){ rate_ntsc=p132_ntsc; cck_fp=(freq<<32)/(rate_ntsc?P132_CCK_NTSC:P126_CCK_HZ); chunk_fp=cck_fp*P126_CHUNK; }
        /* P29 production: suppress all P21-P26 host diagnostic polling,
         * MMU telemetry and UART floods. The scheduler and chipset
         * complete at the original rate. POST uses progress stages only. */
        if(!housekeeper_enabled || !storm_ready) {
            blit_due=0; next=now+ticks_per_line; next_fp=0; chunk_at=0; p126_ticks_cck=0;
            __asm__ volatile("yield");
            continue;
        }
#ifdef FRF_PI5_PI4_RTG_BACKEND
        /* P64: one tiny video operation ONLY when scanline deadline
         * slack exceeds half a PAL line. Never run a full framebuffer
         * conversion, cursor overlay or 4 MB hash in this path. */
        if(p39_hvs_mapped) {
            extern unsigned stormaga_hdmi_rtg_pending_p64(void);
            extern void stormaga_hdmi_rtg_slice_p64(void);
            if(stormaga_hdmi_rtg_pending_p64()) {
                uint64_t before=0;
                __asm__ volatile("mrs %0,cntpct_el0":"=r"(before));
                if((int64_t)(next-before)>(int64_t)(ticks_per_line/2u)) {
                    stormaga_hdmi_rtg_slice_p64();
                    __asm__ volatile("mrs %0,cntpct_el0":"=r"(now));
                }else now=before;
            }
        }
#endif
        if((int64_t)(now-next)<0){__asm__ volatile("yield");continue;}
        if(!scheduler_started){
            scheduler_started=1;
            stormaga_hdmi_progress(8u);
        }
        /* P126: eight colour clocks at a time in real time, as AGA-STORM runs on the Pi 3 and Pi 4. Whole
         * lines ran in one go before, so a register the 68k changed within a line acted on another place. */
        const uint64_t lag=now>next?now-next:0u;
        if(lag>p62_late_peak)__atomic_store_n(&p62_late_peak,
                              (uint32_t)(lag>UINT32_MAX?UINT32_MAX:lag),__ATOMIC_RELAXED);
        if(lag>ticks_per_line*3u)++p62_late_over3;
        if(lag>ticks_per_line*312u){ next=now; next_fp=0; ++p62_capped_frames; ++p126_resyncs; }
        /* catch up at no more than twice real time: interrupts stay evenly spaced */
        if(chunk_at && now-chunk_at<(chunk_fp>>33)){ __asm__ volatile("yield"); continue; }
        chunk_at=now;
        next_fp+=chunk_fp; next+=next_fp>>32; next_fp&=UINT32_MAX;
        p126_lock();
        {
            aga_t *const core=storm_bus.chipset.core;
            aga_run_cycles(core,P126_CHUNK);
            storm_bus.chipset.elapsed_cck+=P126_CHUNK;
            __asm__ volatile("dmb ish":::"memory");
            p126_beam_tick=p126_now(); p126_ticks_cck=(uint32_t)(cck_fp>>32);
            /* The blitter takes as long as the real one: words times the channels in use. The data is
             * there at once; this decides when BBUSY drops and the interrupt comes. */
            if(aga_blit_pending(core)){
                const uint32_t n=aga_blit_count(core);
                if(!blit_due || n!=blit_n){
                    const uint64_t real=((uint64_t)aga_blit_duration(core)*cck_fp)>>32;
                    blit_n=n; blit_due=now+(real>blit_min?real:blit_min);
                }else if(now>=blit_due){ aga_blit_complete(core); blit_due=0; }
            }else blit_due=0;
            /* A CIA timer interrupt no later than this step, not at the end of the line */
            const uint8_t q=frf_stormaga_cia_poll_irqs(&storm_cia);
            if(q&1u)pi5_aga119_custom_write(&storm_bus.chipset,0x00dff09cu,2,0x8008u);
            if(q&2u)pi5_aga119_custom_write(&storm_bus.chipset,0x00dff09cu,2,0xa000u);
        }
        /* inside the lock: an acknowledge by the 68k must not be overwritten by an older level */
        p126_publish_ipl();
        p126_unlock();
        line_cck+=P126_CHUNK;
        if(line_cck<227u)continue;              /* the rest once per line */
        line_cck-=227u;
#ifndef FRF_PI5_PI4_RTG_BACKEND
        /* Consume the donor mixer only on its producing chipset core.
         * Small batches prevent unbounded work in the scanline scheduler. */
        {
            /* P87 Astra: diagnose PCM generation vs HDMI pacing BEFORE
             * altering the proven P86 output. Count completed lines and
             * actual pull returns, not the requested max=16.
             * Single CPU2 writer, OSD-only readers; no per-line logging. */
            extern volatile uint32_t p87_audio_lines,p87_audio_returned,
                                     p87_audio_full16,p87_audio_pull_calls;
            extern void stormaga_hdmi_audio_push(const int16_t *,unsigned);
            int16_t pcm[32];
            p126_lock();
            int frames=pi5_aga119_paula_pull(&storm_bus.chipset,pcm,16,48000);
            p126_unlock();
            ++p87_audio_lines;
            ++p87_audio_pull_calls;
            if(frames==16)++p87_audio_full16;
            if(frames>0){
                p87_audio_returned+=(uint32_t)frames;
                stormaga_hdmi_audio_push(pcm,(unsigned)frames);
            }
        }
#endif
        storm_lines++;
#ifdef FRF_PI5_PI4_RTG_BACKEND
#if !defined(FRF_PI5_P70_QUIET_VIDEO)
        /* Optional P66 diagnostics are OFF in P70 quiet build. */
        if((storm_lines&4095u)==0u){
            /* Authoritative CHIPSET donor state captured by the one
             * scheduler owner (CPU2); these reads are side-effect-free.
             * Do not read CIA ICR or mutate pending IRQs for diagnostics. */
            p66_chip_line=(uint32_t)storm_lines;
            p66_chip_frame=storm_bus.chipset.frames;
            p66_cop_pc=aga_peek_copper_pc(storm_bus.chipset.core);
            p66_cop_wait=aga_peek_copper_diag_v26(storm_bus.chipset.core,11);
            p66_cop_start=aga_peek_copper_diag_v26(storm_bus.chipset.core,10);
            p66_cop_state=aga_peek_copper_diag_v26(storm_bus.chipset.core,3);
            p66_chip_dma=aga_peek_dmacon(storm_bus.chipset.core);
            p66_chip_bpl=aga_peek_reg(storm_bus.chipset.core,0x100u);
            p66_chip_ena=pi5_aga119_custom_read(
                      &storm_bus.chipset,0x00dff01cu,2u);
            p66_chip_req=pi5_aga119_custom_read(
                      &storm_bus.chipset,0x00dff01eu,2u);
            p66_chip_ipl=(uint32_t)frf_stormaga_pi5_ipl(&storm_bus);
            p66_chip_bplpt0=aga_peek_bplpt(storm_bus.chipset.core,0);
            p66_chip_diwstrt=aga_peek_reg(storm_bus.chipset.core,0x08eu);
            p66_chip_ddfstrt=aga_peek_reg(storm_bus.chipset.core,0x092u);
            __asm__ volatile("mrs %0,cntpct_el0":"=r"(
                               p66_chip_timestamp));
            __atomic_add_fetch(&p66_chip_generation,1u,__ATOMIC_RELEASE);
            extern void stormaga_hdmi_rtg_diag_p64(unsigned);
            stormaga_hdmi_rtg_diag_p64((unsigned)storm_lines);
        }
#endif /* !FRF_PI5_P70_QUIET_VIDEO */
#endif
#ifdef FRF_PI5_PI4_RTG_BACKEND
        /* Emulate P96's old HVS DISPSTAT1 on CPU2 at real PAL 50Hz.
         * Hold exact 720 for final 4 PAL lines so guest busy-poll can
         * observe vblank reliably; otherwise scale 0..719. */
        if(p39_hvs_mapped){
            extern void stormaga_hdmi_hvs_tick_p39(unsigned);
            stormaga_hdmi_hvs_tick_p39((unsigned)(storm_lines%312u));
        }
#endif
        /* Lightweight status is used ONLY while the two-second POST
         * is visible. We never paint diagnostics on the Amiga desktop. */
        if((storm_lines&127u)==0u) {
            volatile pi5_usb_ring_v130_t *r=frf_usb_p31_ring();
            stormaga_hdmi_usb_p32((uint32_t)frf_usb_p31_status(),
                  r?r->b[9]:0u,r?r->b[13]:0u,
                  r?(unsigned)pi5_usb_ring_ready_v130(r):0u);
#ifdef FRF_PI5_P43_USB_DIAG
            extern void stormaga_hdmi_usb_kbd_p43(
                 unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,
                 unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
            stormaga_hdmi_usb_kbd_p43(
                (unsigned)frf_usb_p31_status(),
                r?r->b[9]:0u,
                r?r->b[13]:0u,
                r?(unsigned)pi5_usb_ring_ready_v130(r):0u,
                r?r->b[KBD_STATUS203]:0u,
                r?r->b[KBD_HEAD203]:0u,
                r?r->b[KBD_TAIL203]:0u,
                storm_cia.keyboard_events,
                storm_cia.keyboard_acks,
                storm_cia.keyboard_icr_reads,
                storm_cia.edges[0].emitted,
                storm_cia.keyboard_last_raw,
                storm_cia.keyboard_waiting);
#endif
        }
        /* Drain only real RP1 mouse HID reports from endian-neutral ring.
         * The donor StormAGA quadrature bridge updates JOY0DAT/POTGOR. */
        if(frf_usb_p31_started()){
            volatile pi5_usb_ring_v130_t *ring=frf_usb_p31_ring();
            p132_input();
            if(ring && pi5_usb_ring_ready_v130(ring)){
              p75_usb_mouse_ring_full=ring->b[11];
              p75_usb_mouse_bad=ring->b[10];
              p75_mouse_backlog=((unsigned)ring->b[0]-(unsigned)ring->b[1])&127u;
              p75_keyboard_backlog=((unsigned)ring->b[KBD_HEAD203]-
                                     (unsigned)ring->b[KBD_TAIL203])&127u;
            }
        }
        p126_lock();
        p127_ser_line();
        frf_stormaga_cia_line(&storm_cia);
        const uint8_t cia_irq=frf_stormaga_cia_poll_irqs(&storm_cia);
        /* CIA /IRQ remains asserted while a masked ICR source is pending.
         * Reassert Paula PORTS/EXTER if the guest cleared INTREQ before
         * reading ICR. Do not manufacture serial key events. */
        const uint8_t ca=__atomic_load_n(&storm_cia.timer[0].icr_pending,__ATOMIC_ACQUIRE)&
                         __atomic_load_n(&storm_cia.timer[0].icr_mask,__ATOMIC_ACQUIRE);
        const uint8_t cb=__atomic_load_n(&storm_cia.timer[1].icr_pending,__ATOMIC_ACQUIRE)&
                         __atomic_load_n(&storm_cia.timer[1].icr_mask,__ATOMIC_ACQUIRE);
        const uint16_t req=pi5_aga119_custom_read(&storm_bus.chipset,0x00dff01eu,2);
        if((cia_irq&1u)||(ca&&!(req&8u)))
            pi5_aga119_custom_write(&storm_bus.chipset,0x00dff09cu,2,0x8008u);
        if((cia_irq&2u)||(cb&&!(req&0x2000u)))
            pi5_aga119_custom_write(&storm_bus.chipset,0x00dff09cu,2,0xa000u);
        p126_publish_ipl();
        p126_unlock();
        const uint32_t completed=storm_bus.chipset.frames;
        if(completed!=last_frame){
            last_frame=completed;
            const uint32_t *fb=pi5_aga119_framebuffer(&storm_bus.chipset);
            if(fb){
#ifdef FRF_PI5_PI4_RTG_BACKEND
                extern int stormaga_hdmi_present_p39(
                    const uint32_t*,unsigned,unsigned,uint32_t,uint64_t);
                const uint16_t dma=aga_peek_dmacon(storm_bus.chipset.core);
                const uint16_t bpl=aga_peek_reg(storm_bus.chipset.core,0x100u);
                const uint64_t copper=((uint64_t)aga_peek_reg(
                     storm_bus.chipset.core,0x080u)<<16u) |
                     aga_peek_reg(storm_bus.chipset.core,0x082u);
                const uint32_t vbr=__m68k_state?__m68k_state->VBR:0u;
                extern void stormaga_hdmi_p53_irq(unsigned,unsigned);
                stormaga_hdmi_p53_irq(pi5_aga119_custom_read(&storm_bus.chipset,0x00dff01cu,2),
                                     pi5_aga119_custom_read(&storm_bus.chipset,0x00dff01eu,2));
                (void)stormaga_hdmi_present_p39(fb,dma,bpl,vbr,copper);
#else
                extern void stormaga_hdmi_p130_frame(int,int,int,int,int,int);
                int x0=0,x1=0,y0=0,y1=0; const int win=aga_last_frame_window(storm_bus.chipset.core,&x0,&x1,&y0,&y1);
                stormaga_hdmi_p130_frame(aga_is_ntsc(storm_bus.chipset.core),win,x0,x1,y0,y1);
                stormaga_hdmi_present(fb);
#endif
            }
        }

    }
}


/* Called only by the exact upstream BCM2712 PiStorm reset branch.
 * No GPIO/FPGA traffic. Reset guest CPU using the mapped Kickstart
 * vectors; its JIT cache remains upstream-owned. */
void bcm2712_handle_kbreset(struct M68KState *ctx) {
    extern void PPC_PauseForReset(void),PPC_ResumeAfterReset(void),frf_ppc_apply(void);
    if(!ctx)return;
    frf_vblank_reset();
    PPC_PauseForReset();                        /* it uses the RAM this reset hands back */
    frf_ppc_apply();
    /* Match proven PiStorm warm reset: restore AutoConfig chain too. */
    ps_reset_state_machine();
    if(p126_paced){ p126_paced=0; p126_chip_view(0); }
    frf5_reset_apply();
    if(!stormaga_prepare_reset_overlay()){ PPC_ResumeAfterReset(); return; }
    /* Reset branch (ExecutionLoop.c) already saved register context. */
    ctx->INT64=0ULL;
    ctx->VBR=0u;ctx->CACR=0u;ctx->TCR=0u;
    ctx->ITT0=0u;ctx->ITT1=0u;
    ctx->DTT0=0u;ctx->DTT1=0u;
    ctx->MMUSR=0u;ctx->SFC=0u;ctx->DFC=0u;
    ctx->SR=SR_S|SR_IPL;
    uintptr_t zero_addr=0u;
    __asm__ volatile("" : "+r"(zero_addr));
    const volatile uint32_t *vectors=(const volatile uint32_t*)zero_addr;
    ctx->ISP.u32=BE32(vectors[0]);ctx->PC=BE32(vectors[1]);
    __atomic_store_n(&ctx->INTF.IPL,0u,__ATOMIC_RELAXED);
    ctx->JIT_EPOCH = JIT_EPOCH_NEXT_UNITS(ctx->JIT_EPOCH);
    PPC_ResumeAfterReset();
    kprintf("[STORMAGA] Virtual reset: ISP=%08x PC=%08x\n",
            ctx->ISP.u32,ctx->PC);
}
