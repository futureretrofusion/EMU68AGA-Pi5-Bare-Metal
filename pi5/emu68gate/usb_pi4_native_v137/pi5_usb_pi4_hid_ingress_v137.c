/* SPDX-License-Identifier: MIT
 * Native Pi4 HID interrupt-in report handling adapted for Pi5.
 * Boot protocol bytes: buttons, signed dx, signed dy, optional wheel.
 * Pi4's tested composite receiver rules:
 * - only strip descriptor-declared nonzero Report ID
 * - when no ID match, accept only a valid raw 3-4B boot report
 * - never reinterpret an unrelated composite report as a mouse
 * - only actual host interrupt-IN completions are published
 */
#include "pi5_usb_pi4_hid_ingress_v137.h"
int pi5_pi4_mouse_submit_v137(volatile pi5_usb_ring_v130_t *ring,
   const uint8_t *hid,uint32_t bytes,uint8_t id,uint8_t has_id,
   pi5_pi4_hid_stats_v137_t *stats) {
  if(stats) stats->reports++;
  if(!ring || !hid || bytes<3u || bytes>64u || !stats) return -1;
  if(has_id) {
    if(bytes>=4u && hid[0]==id) {
      ++hid;--bytes;
    } else if(!((bytes==3u || bytes==4u) &&
              (hid[0]&0xf8u)==0u)) {
      stats->rejected_id++;return 0;
    }
  }
  if((bytes!=3u && bytes!=4u) || (hid[0]&0xf8u)!=0u) {
    stats->bad++;return -2;
  }
  int rc=pi5_usb_ring_publish_v130(ring,(uint8_t)(hid[0]&7u),
          (int8_t)hid[1],(int8_t)hid[2],
          (int8_t)(bytes==4u?hid[3]:0u));
  if(rc==1) {stats->accepted++;stats->last_buttons=hid[0]&7u;return 1;}
  if(rc==0) {stats->overflows++;return 0;}
  stats->bad++;return -3;
}
