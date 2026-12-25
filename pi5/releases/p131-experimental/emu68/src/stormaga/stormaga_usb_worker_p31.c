/* SPDX-License-Identifier: MIT
 * FRF Pi5 P31 native RP1 USB host: separate little-endian physical CPU1.
 * BE Emu68 and AGA remain on CPU0 / CPU2 without JIT/MEM remapping changes.
 * The worker uses the previously validated v153 StormAGA RP1 xHCI donor.
 */
#include <stdint.h>
#include <stddef.h>
#include "mmu.h"
#include "support.h"
#include "devicetree.h"
#include "bcm2712_rp1.h"
#include "stormaga_pi5_usb_ingress.h"
#define LE_USB_PA_START UINT64_C(0x02200000)
#include "frf_usb_worker_layout_p102.h"
#define LE_USB_ENTRY UINT64_C(0x02200800)
#define LE_USB_DTB_PA UINT64_C(0x02500000)
#define LE_USB_RING_PA UINT64_C(0x02600000)
#define LE_USB_RING_VA UINT64_C(0xF2F00000)
#define LE_USB_MAX_DTB UINT32_C(1048576)
/* The embedded worker changes size whenever host code is linked. Avoid
 * P94's hardcoded 114724-byte preflight, which rejected newer images.
 * Generated ELF layout must also match (checked in the P102 build). */
/* Embed the original independently linked LE worker as byte data in the
 * upstream BE ELF. Its execution on CPU1 uses its own LE text/stack; we do
 * not link foreign ELF symbols into the guest JIT. */
__asm__(".section .rodata.frf_usb_worker_p31,\"a\",@progbits\n"
        ".balign 16\n"
        ".global frf_usb_worker_blob_p31\n"
        "frf_usb_worker_blob_p31:\n"
        ".incbin \"/home/user/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/p131_boot_post/P127_LE_USB.bin\"\n"
        ".global frf_usb_worker_blob_end_p31\n"
        "frf_usb_worker_blob_end_p31:\n"
        ".previous\n");
extern const uint8_t frf_usb_worker_blob_p31[];
extern const uint8_t frf_usb_worker_blob_end_p31[];
static volatile pi5_usb_ring_v130_t *frf_usb_ring_p31;
static volatile int usb_launch_status_p31=-100;
static unsigned usb_launch_attempted_p31;
int frf_usb_p31_started(void) {
    return usb_launch_status_p31==0 && frf_usb_ring_p31!=NULL;
}
/* P127: page next to the ring: MIDI bytes both ways and the list of devices */
#define P127_MIDI_VA UINT64_C(0xF2F01000)
volatile uint8_t *frf_usb_p127_midi(void){ return frf_usb_p31_started()?(volatile uint8_t*)(uintptr_t)P127_MIDI_VA:0; }
int frf_usb_p31_status(void) {return usb_launch_status_p31;}
volatile pi5_usb_ring_v130_t *frf_usb_p31_ring(void) {
    return frf_usb_ring_p31;
}
/* Cores run from physical DRAM address $02200000, with worker BSS
 * zeroed at its exact LE linker addresses. Never guest Fast RAM.
 * Return zero iff PSCI CPU_ON accepts independent core1 startup.
 */
int frf_usb_p31_launch(void) {
    if(usb_launch_attempted_p31)return usb_launch_status_p31;
    usb_launch_attempted_p31=1u;
    const uint64_t actual=(uint64_t)(frf_usb_worker_blob_end_p31-
                                    frf_usb_worker_blob_p31);
    if(actual!=LE_USB_WORKER_BUILD_SIZE ||
       actual>LE_USB_PA_BSS_START-LE_USB_PA_START ||
       actual==0u || actual>UINT32_MAX)
        return usb_launch_status_p31=-1;
    const long dtbytes=dt_total_size();
    const uint8_t *fdt=(const uint8_t*)dt_fdt_base();
    if(!fdt || dtbytes<40 || (uint64_t)dtbytes>LE_USB_MAX_DTB)
        return usb_launch_status_p31=-2;
    const uintptr_t codeva=BCM2712_PA_TO_KVA(LE_USB_PA_START);
    const uintptr_t bssva=BCM2712_PA_TO_KVA(LE_USB_PA_BSS_START);
    const uintptr_t dtbva=BCM2712_PA_TO_KVA(LE_USB_DTB_PA);
    /* FDT RAM exclusion removes this range from the Emu68 allocator,
     * therefore we explicitly create CPU0-only high-KVA access mappings.
     * CPU1 LE physical identity map is independent of CPU0 translation. */
    mmu_map(LE_USB_PA_START,codeva,UINT64_C(0x00300000),
            MMU_ACCESS|MMU_ISHARE|MMU_ATTR_CACHED,0);
    mmu_map(LE_USB_DTB_PA,dtbva,LE_USB_MAX_DTB,
            MMU_ACCESS|MMU_ISHARE|MMU_ATTR_CACHED,0);
    __asm__ volatile("dsb sy; tlbi vmalle1is; dsb sy; isb":::"memory");
    if(mmu_virt2phys(codeva)!=LE_USB_PA_START ||
       mmu_virt2phys(bssva)!=LE_USB_PA_BSS_START ||
       mmu_virt2phys(dtbva)!=LE_USB_DTB_PA)
       return usb_launch_status_p31=-3;
    /* Copy LE image and published original firmware DTB to excluded PA.
     * All writes are before PSCI starts, so no concurrent LE readers. */
    volatile uint8_t *code=(volatile uint8_t*)codeva;
    volatile uint8_t *bss=(volatile uint8_t*)bssva;
    volatile uint8_t *dtb=(volatile uint8_t*)dtbva;
    for(uint32_t i=0;i<(uint32_t)actual;i++)
        code[i]=frf_usb_worker_blob_p31[i];
    for(uint32_t i=0;i<LE_USB_PA_BSS_END-LE_USB_PA_BSS_START;i++)
        bss[i]=0u;
    for(uint32_t i=0;i<(uint32_t)dtbytes;i++)
        dtb[i]=fdt[i];
    arm_flush_cache(codeva,(uint32_t)actual);
    arm_flush_cache(bssva,(uint32_t)(LE_USB_PA_BSS_END-LE_USB_PA_BSS_START));
    arm_flush_cache(dtbva,(uint32_t)dtbytes);
    /* The USB ring is not allowed to share cached guest RAM aliases.
     * Only an explicit uncached kernel VA is used on the BE consumer. */
    mmu_map(LE_USB_RING_PA,LE_USB_RING_VA,PI5_USB_RING_PAGE_SIZE,
            MMU_ACCESS|MMU_ISHARE|MMU_ATTR_UNCACHED,0);
    __asm__ volatile("dsb sy; tlbi vmalle1is; dsb sy; isb":::"memory");
    if(mmu_virt2phys(LE_USB_RING_VA)!=LE_USB_RING_PA)
        return usb_launch_status_p31=-4;
    mmu_map(LE_USB_RING_PA+4096u,P127_MIDI_VA,4096u,MMU_ACCESS|MMU_ISHARE|MMU_ATTR_UNCACHED,0);
    __asm__ volatile("dsb sy; tlbi vmalle1is; dsb sy; isb":::"memory");
    for(unsigned i=0;i<4096u;i++)((volatile uint8_t*)(uintptr_t)P127_MIDI_VA)[i]=0u;
    frf_usb_ring_p31=(volatile pi5_usb_ring_v130_t*)(uintptr_t)LE_USB_RING_VA;
    /* P32 boot-status handshake: CPU0 publishes A0 before PSCI launch.
     * CPU1 changes it to 11 when its LE bootstrap starts and 20+ when
     * original RP1/xHCI worker reaches USB enumeration. This is reported
     * on POST only and does not fabricate device input. */
    for(unsigned i=0;i<PI5_USB_RING_PAGE_SIZE;i++)
        frf_usb_ring_p31->b[i]=0u;
    frf_usb_ring_p31->b[9]=0xa0u;
    __asm__ volatile("dsb sy":::"memory");
    /* LE CPU1 receives a physical FDT context through PSCI x3 -> x0.
     * CPU0 preserves its own BE JIT state and never waits for USB. */
    register uint64_t x0 __asm__("x0")=UINT64_C(0xc4000003);
    register uint64_t x1 __asm__("x1")=UINT64_C(0x100);
    register uint64_t x2 __asm__("x2")=LE_USB_ENTRY;
    register uint64_t x3 __asm__("x3")=LE_USB_DTB_PA;
    __asm__ volatile("smc #0":"+r"(x0):
        "r"(x1),"r"(x2),"r"(x3):
        "x4","x5","x6","x7","x8","x9","x10","x11",
        "x12","x13","x14","x15","x16","x17","memory");
    usb_launch_status_p31=(int)(int32_t)x0;
    return usb_launch_status_p31;
}
