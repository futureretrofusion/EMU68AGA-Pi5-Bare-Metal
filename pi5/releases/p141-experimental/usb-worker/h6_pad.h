/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef H6_PAD_H
#define H6_PAD_H
#include <stdint.h>
enum { PAD_HID=1,PAD_SHANWAN,PAD_X360,PAD_X360W,PAD_GIP,PAD_220D,PAD_SWITCH };
/* [1] joystick port, [0] mouse port. bits 0-15 JOYxDAT, 16 fire 1, 17 fire 2, 18 fire 3 */
extern volatile uint32_t h6_pad_port[2];
/* HID pads the Pi 3 / Pi 4 builds know by number; 0 = go by the report descriptor alone */
int h6_pad_hid_kind(unsigned vid,unsigned pid);
int h6_pad_vendor_kind(unsigned vid,unsigned ifn,unsigned cls,unsigned sub,unsigned proto);
/* slot index or -1; desc for every HID kind */
int h6_pad_add(unsigned hc,unsigned addr,unsigned ifn,int kind,const uint8_t *desc,unsigned dlen);
void h6_pad_clear(unsigned hc);
/* returns 1 when a wireless pad has just joined (its light should be set) */
int h6_pad_report(int slot,const uint8_t *b,unsigned n);
#endif
