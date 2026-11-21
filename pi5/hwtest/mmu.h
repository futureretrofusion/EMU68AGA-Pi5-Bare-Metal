/* SPDX-License-Identifier: MIT
 * Pi 5 hardware probe: deliberately only the 68K/JIT diagnostic mappings.
 */
#ifndef FRF_PI5_HW_MMU_H
#define FRF_PI5_HW_MMU_H
#include <stdint.h>
#define FRF_PI5_JIT_RW_VA UINT64_C(0x40000000)
#define FRF_PI5_JIT_RX_VA UINT64_C(0x40200000)
#define FRF_PI5_JIT_SIZE UINT64_C(0x4000)
#define FRF_PI5_UART_PA UINT64_C(0x107d001000)
#define FRF_PI5_PAGE_SIZE 4096u

struct pi5_hw_mmu {
    uint64_t ttbr0;
    uint64_t mair;
    uint64_t tcr;
    uint64_t image_begin;
    uint64_t image_end;
    uint64_t jit_physical;
    uint64_t uart_pte;
    uint64_t rw_pte;
    uint64_t rx_pte;
    uint64_t framebuffer_pa;
    uint64_t framebuffer_bytes;
};
int pi5_hw_mmu_prepare(struct pi5_hw_mmu *out, uint64_t parange);
/* Adds only the framebuffer's exact 4KiB RAM pages, no broad RAM window. */
int pi5_hw_mmu_map_framebuffer(struct pi5_hw_mmu *out,
                               uintptr_t framebuffer_pa, uint32_t bytes);
uint64_t pi5_hw_read_currentel(void);
uint64_t pi5_hw_read_sctlr(void);
uint64_t pi5_hw_read_parange(void);
int pi5_hw_enter_el1(void);
void pi5_hw_mmu_enable(uint64_t ttbr0, uint64_t mair, uint64_t tcr);
#endif
