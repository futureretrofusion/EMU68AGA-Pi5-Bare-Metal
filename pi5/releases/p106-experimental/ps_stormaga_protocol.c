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


static uintptr_t storm_chip_first_pa;
volatile unsigned char bus_lock=0;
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
static uint8_t p104_seen_aga_osd,p104_seen_aga_nav;
volatile uint32_t p104_aga_osd_receipts,p104_aga_nav_receipts;
static void p90_arm_hotkeys_tick(void){
    if(!frf_usb_p31_started())return;
    volatile pi5_usb_ring_v130_t *ring=frf_usb_p31_ring();
    if(!ring || !pi5_usb_ring_ready_v130(ring))return;
    const uint8_t osd=ring->b[0xf80u];
    const uint8_t reset=ring->b[0xf81u];
    /* P104: independent AGAStorm OSD route, NEVER open the ARM P81 menu
     * for Ctrl+Left Alt+F12. Ring is uncached on BE CPU2 / LE CPU1. */
    const uint8_t agh=ring->b[0xf82u];
    const uint8_t navseq=ring->b[0xf84u];
    const uint8_t navkey=ring->b[0xf83u];
    if(agh!=p104_seen_aga_osd){
        const uint8_t count=(uint8_t)(agh-p104_seen_aga_osd);
        p104_seen_aga_osd=agh;
        p104_aga_osd_receipts+=(uint32_t)count;
        if(count&1u)stormaga_pi5_osd_p104_control(1u);
    }
    if(navseq!=p104_seen_aga_nav){
        p104_seen_aga_nav=navseq;
        ++p104_aga_nav_receipts;
        const unsigned cmd=navkey==0x52u?2u:navkey==0x51u?3u:
                           navkey==0x50u?4u:navkey==0x4fu?5u:
                           navkey==0x28u?6u:navkey==0x29u?7u:0u;
        if(cmd)stormaga_pi5_osd_p104_control(cmd);
    }
    ring->b[0xf86u]=(uint8_t)stormaga_pi5_osd_p104_visible();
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
static unsigned int sw_read(uint32_t address,unsigned bytes) {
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
        if(frf_stormaga_cia_read(&storm_cia,address,bytes,&value))
            return p67_read_result(address,bytes,value);
    }
    if(storm_ready && address==UINT32_C(0xbfe001) && bytes==1u) {
        (void)frf_stormaga_pi5_read(&storm_bus,address,bytes,&value);
        return p67_read_result(address,bytes,(value&~1u)|(overlay&1u));
    }
    /* P94: P89 covered only a 16-bit access to JOY1DAT ($DFF00C).
     * Some games access JOY0DAT+JOY1DAT as a longword from $DFF00A
     * or fetch JOY1DAT as high/low byte. The physical HID pad remains
     * port 1; preserve real mouse/port 0 values and all original
     * chipset reads if there is no VALID gamepad report. */
    if(storm_ready) {
        const uint8_t state=p89_usb_port_state_guest();
        if(state&128u){
            const uint16_t joy1=p89_joy1_value(state);
            if(address==UINT32_C(0x00dff00c) && bytes==2u)
                return p67_read_result(address,bytes,joy1);
            if(address==UINT32_C(0x00dff00c) && bytes==1u)
                return p67_read_result(address,bytes,(uint8_t)(joy1>>8u));
            if(address==UINT32_C(0x00dff00d) && bytes==1u)
                return p67_read_result(address,bytes,(uint8_t)joy1);
            if(address==UINT32_C(0x00dff00a) && bytes==4u){
                uint32_t joy0=0u;
                if(frf_stormaga_pi5_read(&storm_bus,
                      UINT32_C(0x00dff00a),2u,&joy0))
                    return p67_read_result(address,bytes,
                             ((joy0&65535u)<<16u)|joy1);
            }
        }
    }
    if(storm_ready && frf_stormaga_pi5_read(&storm_bus,address,bytes,&value))
        return p67_read_result(address,bytes,value);
    storm_unsupported_reads++;
    return bytes==1u?0xffu:bytes==2u?0xffffu:UINT32_C(0xffffffff);
}
static void sw_write(uint32_t address,unsigned bytes,uint32_t value) {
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

int stormaga_prepare_reset_overlay(void){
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
static int frf_usb_p31_accept_key(void *ctx,uint8_t amiga_raw){
    return frf_stormaga_cia_usb_key((frf_stormaga_cia_t*)ctx,amiga_raw);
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
    /* P28: at least 20 microseconds between first observed busy blit and
     * its hardware-visible completion. This is NOT a CPU slowdown. */
    const uint64_t blit_delay_ticks=(freq+UINT64_C(49999))/UINT64_C(50000);
    frf_stormaga_blitter_service_v28_t blit28={0};
    const uint64_t fan_period=freq*2u;
    uint64_t last_fan_tick=0;
    uint32_t last_frame=0u;
    unsigned scheduler_started=0u;
    uint64_t next=0;
    __asm__ volatile("mrs %0,cntpct_el0":"=r"(next));
    for(;;){
        uint64_t now=0;
        __asm__ volatile("mrs %0,cntpct_el0":"=r"(now));
        if(now-last_fan_tick>=fan_period){
            last_fan_tick=now;
            stormaga_fan_tick();
        }
        /* Run before the housekeeper gate and PAL deadlines: WHDLoad
         * can own CIA interrupts and temporarily change native video,
         * but cannot disable an ARM-level OSD/reset shortcut. */
        p90_arm_hotkeys_tick();
        /* P29 production: suppress all P21-P26 host diagnostic polling,
         * MMU telemetry and UART floods. The scheduler and chipset
         * complete at the original rate. POST uses progress stages only. */
        if(!housekeeper_enabled || !storm_ready) {
            blit28.armed=0;
            next=now+ticks_per_line;
            __asm__ volatile("yield");
            continue;
        }
        /* P28: SERVICE ON EVERY CPU2 PASS, including passes between PAL
         * scanline deadlines. P27 had no call to aga_blit_complete(), so
         * Kickstart's DMACONR.BBUSY polling loop at $FAC23A never exited.
         * CPU0 starts the blit via BLTSIZE. CPU2 completes it with the
         * original donor path after the minimum wall-clock delay. */
        (void)frf_stormaga_blitter_tick_v28(&blit28,
                    storm_bus.chipset.core,now,blit_delay_ticks);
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
        /* P62: preserve real PAL time debt after firmware framebuffer
         * conversion. P53 discarded 100+ scanlines if 1920x1080 work
         * took several milliseconds; native WHDLoad then saw a chipset
         * clock running slower than wall clock.
         * Keep the SAME full-line AGA core and guest CPU as booted P53.
         * Cap to one complete PAL frame of catch-up; excess is reported
         * but cannot trap CPU2 in an unbounded replay. */
        const uint64_t lag=now>next?now-next:0u;
        if(lag>p62_late_peak)__atomic_store_n(&p62_late_peak,
                              (uint32_t)(lag>UINT32_MAX?UINT32_MAX:lag),
                              __ATOMIC_RELAXED);
        if(lag>ticks_per_line*3u)++p62_late_over3;
        if(lag>ticks_per_line*312u){
            next=now-ticks_per_line*312u;
            ++p62_capped_frames;
        }
        next+=ticks_per_line;
        frf_stormaga_pi5_run_line(&storm_bus);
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
            int frames=pi5_aga119_paula_pull(&storm_bus.chipset,pcm,16,48000);
            ++p87_audio_lines;
            ++p87_audio_pull_calls;
            if(frames==16)++p87_audio_full16;
            if(frames>0){
                p87_audio_returned+=(uint32_t)frames;
                stormaga_hdmi_audio_push(pcm,(unsigned)frames);
            }
        }
#endif
        /* The run_line() call has completed the previous beam line and
         * the donor publishes the NEXT line's beam word. Timestamp it
         * immediately, in the same counter domain used by CPU0 reads. */
        {
            uint64_t line_start=0;
            __asm__ volatile("isb; mrs %0,cntpct_el0":
                             "=r"(line_start)::"memory");
            pi5_aga119_beam_publish_v24(&storm_bus.chipset,line_start,
                                         (uint32_t)freq);
        }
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
            const int m=frf_stormaga_pi5_usb_drain(
                       &storm_bus,ring,PI5_USB_RING_MAX_CONSUME);
            const int k=frf_stormaga_pi5_usb_drain_keys(
                       ring,frf_usb_p31_accept_key,&storm_cia,16u);
            if(m>0)__atomic_add_fetch(&p75_mouse_reports_to_aga,
                                          (uint32_t)m,__ATOMIC_RELAXED);
            if(k>0)__atomic_add_fetch(&p75_amiga_key_packets,
                                          (uint32_t)k,__ATOMIC_RELAXED);
            if(ring && pi5_usb_ring_ready_v130(ring)){
              p75_usb_mouse_ring_full=ring->b[11];
              p75_usb_mouse_bad=ring->b[10];
              p75_mouse_backlog=((unsigned)ring->b[0]-(unsigned)ring->b[1])&127u;
              p75_keyboard_backlog=((unsigned)ring->b[KBD_HEAD203]-
                                     (unsigned)ring->b[KBD_TAIL203])&127u;
            }
        }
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
        if(__m68k_state){
            unsigned ipl=(unsigned)frf_stormaga_pi5_ipl(&storm_bus);
            if(ipl>7u)ipl=7u;
            __atomic_store_n(&__m68k_state->INTF.IPL,(uint8_t)ipl,
                             __ATOMIC_RELAXED);
            if(ipl)__asm__ volatile("sev":::"memory");
        }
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
    if(!ctx)return;
    /* Match proven PiStorm warm reset: restore AutoConfig chain too. */
    ps_reset_state_machine();
    if(!stormaga_prepare_reset_overlay())return;
    extern uint32_t EPOCH;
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
    ++EPOCH;
    kprintf("[STORMAGA] Virtual reset: ISP=%08x PC=%08x\n",
            ctx->ISP.u32,ctx->PC);
}
