/* SPDX-License-Identifier: MIT
 * Pi4-tested ARM HID boot mouse event -> Pi5 BE Emu68AGA xendian ring.
 */
#ifndef PI5_USB_PI4_HID_INGRESS_V137_H
#define PI5_USB_PI4_HID_INGRESS_V137_H
#include <stdint.h>
#include "../pi5_usb_ring_v130.h"
typedef struct {
  uint32_t reports, accepted, bad, rejected_id, overflows, no_mouse;
  uint8_t id, has_id, last_buttons;
} pi5_pi4_hid_stats_v137_t;
int pi5_pi4_mouse_submit_v137(volatile pi5_usb_ring_v130_t *ring,
  const uint8_t *hid,uint32_t bytes,uint8_t id,uint8_t has_id,
  pi5_pi4_hid_stats_v137_t *stats);
#endif
