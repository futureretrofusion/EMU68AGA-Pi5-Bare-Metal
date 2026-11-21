/* SPDX-License-Identifier: MIT
 * Pi5-only, 4KiB-granule EL1 stage-1 short-lived hardware test mappings.
 * Never map the live Pi3/Pi4 RAM, DMA or legacy device addresses.
 */
#include "mmu.h"
#include <stdint.h>

#define TABLE_VALID UINT64_C(3)
#define PAGE_VALID UINT64_C(3)
#define AF (UINT64_C(1)<<10)
#define SH_ISH (UINT64_C(3)<<8)
#define AP_RO_EL1 (UINT64_C(2)<<6)
#define ATTR_DEVICE (UINT64_C(1)<<2)
#define ATTR_NORMAL_NC (UINT64_C(2)<<2)
#define PXN (UINT64_C(1)<<53)
#define UXN (UINT64_C(1)<<54)
#define ADDR_MASK UINT64_C(0x0000fffffffff000)
#define TEXT_RO_EXEC (PAGE_VALID|AF|SH_ISH|AP_RO_EL1|UXN)
#define DATA_RW_XN (PAGE_VALID|AF|SH_ISH|PXN|UXN)
#define JIT_RX (PAGE_VALID|AF|SH_ISH|AP_RO_EL1|UXN)
#define DEVICE_RW_XN (PAGE_VALID|AF|ATTR_DEVICE|PXN|UXN)
#define FB_RW_NC (PAGE_VALID|AF|SH_ISH|ATTR_NORMAL_NC|PXN|UXN)

#define IDX_L0(x) (((x)>>39)&511u)
#define IDX_L1(x) (((x)>>30)&511u)
#define IDX_L2(x) (((x)>>21)&511u)
#define IDX_L3(x) (((x)>>12)&511u)

#define PAGE_ARRAY(name) static uint64_t name[512] __attribute__((aligned(4096)))
PAGE_ARRAY(l0);
PAGE_ARRAY(l1);
PAGE_ARRAY(l2_low);
PAGE_ARRAY(l3_low);
PAGE_ARRAY(l2_alias);
PAGE_ARRAY(l3_rw);
PAGE_ARRAY(l3_rx);
PAGE_ARRAY(l2_uart);
PAGE_ARRAY(l3_uart);
/* 40MiB firmware buffer plus unaligned ends crosses at most 21 2MiB spans. */
static uint64_t fb_l3[21][512] __attribute__((aligned(4096)));
static uint8_t jit_backing[FRF_PI5_JIT_SIZE] __attribute__((aligned(4096)));

extern char __image_start[], __image_end[], __text_start[], __text_end[],
            __rodata_end[], __stack_bottom[];
static uint64_t address(const void *p) { return (uint64_t)(uintptr_t)p; }
static uint64_t descriptor(const void *table) {
    return (address(table)&ADDR_MASK)|TABLE_VALID;
}
static int page_aligned(uint64_t x) { return (x & 4095u)==0; }
static uint64_t normal_page(uint64_t pa, uint64_t flags) {
    return (pa & ADDR_MASK)|flags;
}

/* Tests can inspect the descriptor outputs. No MMU is enabled here.
 * Only low physical 0x80000..image-end, 16KiB alias and ONE UART 4KiB
 * page are translated. In particular no speculative MMIO mappings.
 */
int pi5_hw_mmu_prepare(struct pi5_hw_mmu *out, uint64_t parange) {
    if (!out || parange < 2u || parange > 5u) return -1;
    const uint64_t begin=address(__image_start);
    const uint64_t image_end=address(__image_end);
    const uint64_t text_begin=address(__text_start);
    const uint64_t text_end=address(__text_end);
    const uint64_t ro_end=address(__rodata_end);
    const uint64_t stack_bottom=address(__stack_bottom);
    const uint64_t backing=address(jit_backing);
    if(begin!=UINT64_C(0x80000) || text_begin!=begin ||
       image_end>UINT64_C(0x200000) ||
       !page_aligned(text_end) || !page_aligned(ro_end) ||
       !page_aligned(image_end) || !page_aligned(backing) ||
       !(begin<text_end && text_end<=ro_end &&
         ro_end<=stack_bottom && stack_bottom<image_end) ||
       backing<ro_end || backing+FRF_PI5_JIT_SIZE>image_end)
        return -2;
    if(IDX_L0(FRF_PI5_JIT_RW_VA)!=0 ||
       IDX_L0(FRF_PI5_UART_PA)!=0 ||
       IDX_L1(FRF_PI5_JIT_RW_VA)!=1 ||
       IDX_L1(FRF_PI5_JIT_RX_VA)!=1 ||
       IDX_L1(FRF_PI5_UART_PA)==0)
        return -3;
    l0[0]=descriptor(l1);
    l1[0]=descriptor(l2_low);
    l1[1]=descriptor(l2_alias);
    l1[IDX_L1(FRF_PI5_UART_PA)]=descriptor(l2_uart);
    l2_low[0]=descriptor(l3_low);
    l2_alias[IDX_L2(FRF_PI5_JIT_RW_VA)]=descriptor(l3_rw);
    l2_alias[IDX_L2(FRF_PI5_JIT_RX_VA)]=descriptor(l3_rx);
    l2_uart[IDX_L2(FRF_PI5_UART_PA)]=descriptor(l3_uart);

    for(uint64_t addr=begin;addr<image_end;addr+=4096u) {
        const uint64_t flags = addr<text_end ? TEXT_RO_EXEC :
                               addr<ro_end ? (TEXT_RO_EXEC|PXN) : DATA_RW_XN;
        l3_low[IDX_L3(addr)]=normal_page(addr,flags);
    }
    const uint64_t pages=FRF_PI5_JIT_SIZE/FRF_PI5_PAGE_SIZE;
    for(uint64_t i=0;i<pages;i++) {
        const uint64_t pa=backing+i*FRF_PI5_PAGE_SIZE;
        l3_rw[IDX_L3(FRF_PI5_JIT_RW_VA)+i]=normal_page(pa,DATA_RW_XN);
        l3_rx[IDX_L3(FRF_PI5_JIT_RX_VA)+i]=normal_page(pa,JIT_RX);
    }
    l3_uart[IDX_L3(FRF_PI5_UART_PA)]=normal_page(FRF_PI5_UART_PA,DEVICE_RW_XN);

    /* TCR_EL1: 4KiB TG0; 48-bit VA; inner-shareable writeback cache;
     * TTBR1 disabled; IPS is derived from CPU ID_AA64MMFR0_EL1.PARange.
     */
    const uint64_t tcr=(16u) | (1u<<8) | (1u<<10) | (3u<<12) |
                        (1u<<23) | (parange<<32);
    out->ttbr0=address(l0);
    out->mair=UINT64_C(0x004400ff); /* attr0 WB, attr1 Device-nGnRnE, attr2 Normal-NC */
    out->tcr=tcr;
    out->image_begin=begin;
    out->image_end=image_end;
    out->jit_physical=backing;
    out->uart_pte=l3_uart[IDX_L3(FRF_PI5_UART_PA)];
    out->rw_pte=l3_rw[IDX_L3(FRF_PI5_JIT_RW_VA)];
    out->rx_pte=l3_rx[IDX_L3(FRF_PI5_JIT_RX_VA)];

    if((out->rw_pte&ADDR_MASK)!=(out->rx_pte&ADDR_MASK) ||
       !(out->rw_pte&PXN) || !(out->rw_pte&UXN) ||
       (out->rx_pte&PXN) || !(out->rx_pte&AP_RO_EL1) ||
       (out->uart_pte&ADDR_MASK)!=(FRF_PI5_UART_PA&ADDR_MASK) ||
       !(out->uart_pte&ATTR_DEVICE))
        return -4;
    return 0;
}

/* Called BEFORE enabling the EL1 MMU, after a firmware framebuffer
 * allocation was fully validated in display.c. Map only buffer pages,
 * never turn the whole physical RAM region into an identity window.
 */
int pi5_hw_mmu_map_framebuffer(struct pi5_hw_mmu *out,
                               uintptr_t physical,uint32_t bytes) {
    if(!out || !out->ttbr0 || bytes==0 || bytes>UINT32_C(0x02800000) ||
       physical<UINT64_C(0x200000) ||
       physical>=UINT64_C(0x40000000) ||
       (uint64_t)physical+bytes>UINT64_C(0x40000000))
        return -1;
    const uint64_t first=(uint64_t)physical&~UINT64_C(0xfff);
    const uint64_t last=((uint64_t)physical+(uint64_t)bytes+
                         UINT64_C(0xfff))&~UINT64_C(0xfff);
    uint32_t table_count=0;
    uint64_t block=UINT64_MAX;
    for(uint64_t pa=first;pa<last;pa+=4096u) {
        const uint64_t section=pa&~UINT64_C(0x1fffff);
        if(section!=block) {
            if(table_count>=21u ||
               IDX_L0(pa)!=0u || IDX_L1(pa)!=0u ||
               l2_low[IDX_L2(pa)]!=0u)
                return -2;
            block=section;
            l2_low[IDX_L2(pa)]=descriptor(fb_l3[table_count++]);
        }
        fb_l3[table_count-1u][IDX_L3(pa)]=normal_page(pa,FB_RW_NC);
    }
    out->framebuffer_pa=physical;
    out->framebuffer_bytes=bytes;
    return 0;
}
