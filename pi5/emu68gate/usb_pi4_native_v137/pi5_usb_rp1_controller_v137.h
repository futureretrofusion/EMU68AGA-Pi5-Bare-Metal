/* SPDX-License-Identifier: MIT
 * Two RP1 independent xHCI controllers, scan all root PORTSCs.
 * Read only, no DMA/reset, no startup dependency on a USB mouse.
 */
#ifndef PI5_USB_RP1_CONTROLLER_V137_H
#define PI5_USB_RP1_CONTROLLER_V137_H
#include <stdint.h>
#include "../pi5_rp1_xhci_v129.h"
int pi5_usb_rp1_pick_v137(pi5_rp1_xhci_read32_v129 reader,
    void *ctx,uint64_t *base,unsigned *controller,unsigned *rootport);
#endif
