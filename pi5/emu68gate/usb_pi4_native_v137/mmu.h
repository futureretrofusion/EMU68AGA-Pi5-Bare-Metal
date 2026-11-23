/* CPU1 Pi5 LE worker runs identity-mapped with MMU disabled.
 * NEVER use this shim on core0 or with SCTLR_EL1.M=1.
 * Do not guess DMA address: the Pi5 adapter validates dma-ranges.
 */
#pragma once
#include <stdint.h>
static inline uintptr_t mmu_virt2phys(uintptr_t va){return va;}
