/* SPDX-License-Identifier: MIT */
#ifndef PI5_USB_PI4_DMA_FDT_V137_H
#define PI5_USB_PI4_DMA_FDT_V137_H
#include <stdint.h>
int pi5_usb_pi4_dma_from_fdt_v137(const void *dtb,
  uint64_t *cpu,uint64_t *pcie,uint64_t *size);
#endif
