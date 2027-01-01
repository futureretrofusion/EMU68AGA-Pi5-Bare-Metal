/* SPDX-License-Identifier: MIT
 * Pi5 RP1 USB discovery from firmware FDT. Read-only and bounded.
 * Does not assume that a matching DT node means its PCIe BAR is live.
 */
#ifndef PI5_RP1_FDT_V129_H
#define PI5_RP1_FDT_V129_H
#include <stdint.h>
typedef struct {
  uint32_t rp1_nodes;
  uint32_t dwc3_usb_nodes;
  uint32_t usb0_named;
  uint32_t usb1_named;
} pi5_rp1_fdt_usb_v129_t;
int pi5_rp1_fdt_usb_v129(const void *dtb,pi5_rp1_fdt_usb_v129_t *out);
#endif
