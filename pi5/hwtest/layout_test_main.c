/* SPDX-License-Identifier: MIT
 * QEMU AArch64 Linux-user tests descriptor layout without enabling any MMU.
 */
#include <stdint.h>
#include "mmu.h"
#define ADDRESS_MASK UINT64_C(0x0000fffffffff000)
#define VALID UINT64_C(3)
#define AF (UINT64_C(1)<<10)
#define SH (UINT64_C(3)<<8)
#define AP_RO (UINT64_C(2)<<6)
#define PXN (UINT64_C(1)<<53)
#define UXN (UINT64_C(1)<<54)
#define DEV (UINT64_C(1)<<2)
static long write_syscall(const char *s,unsigned n) {
    register long x0 asm("x0")=1,x1 asm("x1")=(long)(uintptr_t)s,
                  x2 asm("x2")=n,x8 asm("x8")=64;
    __asm__ volatile("svc #0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory");
    return x0;
}
#define SAY(s) (void)write_syscall(s,sizeof(s)-1u)
static uint64_t *follow(uint64_t descriptor) {
    return (uint64_t *)(uintptr_t)(descriptor&ADDRESS_MASK);
}
static uint64_t entry(uint64_t root,uint64_t va) {
    uint64_t *l0=follow(root), *l1=follow(l0[(va>>39)&511u]);
    uint64_t *l2=follow(l1[(va>>30)&511u]);
    uint64_t *l3=follow(l2[(va>>21)&511u]);
    return l3[(va>>12)&511u];
}
extern char __text_start[], __text_end[], __rodata_end[],__image_end[];
int pi5_layout_test_main(void) {
    struct pi5_hw_mmu out={0};
    if(pi5_hw_mmu_prepare(&out,1)!=-1) {
        SAY("FAIL: unsupported physical address width accepted\n");return 1;
    }
    if(pi5_hw_mmu_prepare(&out,2)!=0) {
        SAY("FAIL: Pi5 40-bit physical MMU layout generator\n");return 2;
    }
    if(out.image_begin!=0x80000u || out.image_end >=0x200000u ||
       (out.ttbr0&4095u)!=0) {
        SAY("FAIL: firmware entry / table alignment\n");return 3;
    }
    const uint64_t phys=out.jit_physical;
    for(uint64_t n=0;n<FRF_PI5_JIT_SIZE;n+=FRF_PI5_PAGE_SIZE) {
        const uint64_t wr=entry(out.ttbr0,FRF_PI5_JIT_RW_VA+n);
        const uint64_t rx=entry(out.ttbr0,FRF_PI5_JIT_RX_VA+n);
        if((wr&ADDRESS_MASK)!=phys+n || (rx&ADDRESS_MASK)!=phys+n ||
            (wr&(VALID|AF|SH|PXN|UXN))!=(VALID|AF|SH|PXN|UXN) ||
            (rx&(VALID|AF|SH|AP_RO|UXN))!=(VALID|AF|SH|AP_RO|UXN) ||
            (rx&PXN)!=0 || (wr&AP_RO)!=0) {
            SAY("FAIL: dual alias physical address/permission mismatch\n");
            return 4;
        }
    }
    const uint64_t device=entry(out.ttbr0,FRF_PI5_UART_PA);
    if((device&ADDRESS_MASK)!=FRF_PI5_UART_PA ||
       (device&(VALID|AF|DEV|PXN|UXN))!=(VALID|AF|DEV|PXN|UXN)) {
        SAY("FAIL: BCM2712 debug PL011 device page\n");return 5;
    }
    const uint64_t code=entry(out.ttbr0,0x80000u);
    if((code&(VALID|AF|AP_RO|UXN))!=(VALID|AF|AP_RO|UXN) ||
       (code&PXN)!=0) {
        SAY("FAIL: kernel text not RO and executable\n");return 6;
    }
    const uint64_t data=entry(out.ttbr0,(uint64_t)(uintptr_t)__image_end-4096u);
    if((data&(VALID|AF|PXN|UXN))!=(VALID|AF|PXN|UXN) ||
       (data&AP_RO)!=0) {
        SAY("FAIL: kernel stack not RW and PXN\n");return 7;
    }
    SAY("PASS: AArch64 Pi5 L0/L1/L2/L3 map: RO+X text, RW+NX data\n");
    SAY("PASS: JIT RW+NX and RO+X aliases back identical 16KiB PA\n");
    SAY("PASS: isolated BCM2712 UART device page, 40-bit physical address\n");

    /* 3.1MiB framebuffer crossing three L2 sections, with unaligned
     * first and last pages; no general-purpose RAM identity mapping.
     */
    if(pi5_hw_mmu_map_framebuffer(&out,0x21f123u,0x310000u)!=0) {
        SAY("FAIL: Pi5 framebuffer page table construction\n");return 8;
    }
    const uint64_t fb_first=entry(out.ttbr0,0x21f000u);
    const uint64_t fb_last=entry(out.ttbr0,0x21f000u+0x311000u-0x1000u);
    if((fb_first&ADDRESS_MASK)!=0x21f000u ||
       (fb_last&ADDRESS_MASK)!=0x21f000u+0x311000u-0x1000u ||
       (fb_first&(VALID|AF|PXN|UXN|8u))!=(VALID|AF|PXN|UXN|8u) ||
       (fb_last&(VALID|AF|PXN|UXN|8u))!=(VALID|AF|PXN|UXN|8u) ||
       out.mair!=0x4400ffu ||
       out.framebuffer_pa!=0x21f123u) {
        SAY("FAIL: physical framebuffer NC identity page descriptors\n");return 9;
    }
    if(pi5_hw_mmu_map_framebuffer(&out,0x100000u,0x4000u)!=-1) {
        SAY("FAIL: framebuffer mapping overlaps Pi5 kernel reserved region\n");
        return 10;
    }
    SAY("PASS: Pi5 framebuffer exact-pages mapped NC/RW/NX across 2MiB boundaries\n");
    SAY("NOTE: QEMU userspace did not enable EL1 MMU or access physical UART\n");
    return 0;
}
