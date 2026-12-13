/* SPDX-License-Identifier: MIT
 * Physically shared RP1 USB ring to StormAGA mouse/gameport consumer.
 */
#ifndef FRF_STORMAGA_PI5_USB_INGRESS_H
#define FRF_STORMAGA_PI5_USB_INGRESS_H
#include "stormaga_pi5_bus.h"
#include "../emu68gate/pi5_usb_ring_v130.h"
#include "../emu68gate/pi5_kbd_v203.h"
/* 1..budget reports delivered; 0 empty; -1 missing/invalid ring.
 * Does not touch keyboard or write RDB. */
int frf_stormaga_pi5_usb_drain(frf_stormaga_pi5_bus_t *bus,
      volatile pi5_usb_ring_v130_t *ring,unsigned budget);
/* Deliver Amiga raw scan codes from existing LE RP1 keyboard queue.
 * CIA handshake sink returns 0 when not ready: packet is NOT consumed. */
typedef int (*frf_stormaga_key_accept_fn)(void *ctx,uint8_t raw);
int frf_stormaga_pi5_usb_drain_keys(
    volatile pi5_usb_ring_v130_t *ring,
    frf_stormaga_key_accept_fn accept,void *ctx,unsigned budget);
#endif
