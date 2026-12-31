/* SPDX-License-Identifier: MIT
 * P89 guest Amiga joystick port1 backed by physical Pi5 RP1 HID Gamepad.
 * BE core reads LE core1's uncached 4KB byte-only shared ring.
 */
#ifndef FRF_PI5_HID_PAD_GUEST_P89_H
#define FRF_PI5_HID_PAD_GUEST_P89_H
#include <stdint.h>
#include "stormaga_usb_worker_p31.h"
/* 0xf90 and 0xf91 were reserved for P89 pad producer, outside keyboard
 * ring at 0xc00 and host OSD/reset sequence bytes 0xf80-0xf81. */
#define P89_RING_SEQ 0xf90u
#define P89_RING_STATE 0xf91u
/* P127: bits 5 and 6 are fire 2 and 3; the second pad has its own pair of bytes for the mouse port */
static inline uint8_t p127_usb_port_state_guest(unsigned at) {
    volatile pi5_usb_ring_v130_t *r=frf_usb_p31_ring();
    if(!r || !pi5_usb_ring_ready_v130(r))return 0u;
    for(unsigned n=0;n<3u;n++){
        const uint8_t a=r->b[at];
        pi5_usb_ring_barrier_v130();
        const uint8_t state=r->b[at+1u];
        pi5_usb_ring_barrier_v130();
        const uint8_t b=r->b[at];
        if(a==b && !(a&1u))
            return (state&128u)?state:0u;
    }
    return 0u;
}
static inline uint8_t p89_usb_port_state_guest(void){ return p127_usb_port_state_guest(P89_RING_SEQ); }
static inline uint8_t p127_usb_port0_state_guest(void){ return p127_usb_port_state_guest(0xf88u); }
static inline uint16_t p89_joy1_value(uint8_t state) {
    const unsigned l=!!(state&1u),r=!!(state&2u);
    const unsigned u=!!(state&4u),d=!!(state&8u);
    return (uint16_t)((l<<9u)|((l^u)<<8u)|(r<<1u)|(r^d));
}
static inline uint16_t p89_usb_joy1dat_guest(void) {
    return p89_joy1_value(p89_usb_port_state_guest());
}
#endif
