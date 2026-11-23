/* SPDX-License-Identifier: MIT
 * Pi5 RP1-specific port of working Pi4 ARM native xHCI infrastructure.
 * Controller geometry is xHCI 1.1/1.2 and reusable; BAR + DMA translation
 * is NOT the same as Pi4 VL805. Fail closed until proved by firmware/FDT.
 */
#ifndef PI5_USB_PI4_PLATFORM_V137_H
#define PI5_USB_PI4_PLATFORM_V137_H
#include <stdint.h>
#include "../pi5_rp1_xhci_v129.h"
typedef int (*pi5_mmio_read_v137)(void *ctx,uint64_t addr,uint32_t *value);
int pi5_pi4_host_platform_prepare_v137(uint64_t rp1_usb_phys,
   uint64_t dma_cpu,uint64_t dma_bus,uint64_t dma_bytes,
   pi5_mmio_read_v137 read,void *context);
uint32_t pi5_pi4_host_platform_state_v137(void);
#endif
