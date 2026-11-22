/* SPDX-License-Identifier: MIT
 * FRF Pi5 native USB HID mouse -> original 68K mouse registers.
 * Non-invented input only. LE/RP1 producer, BE/EMU68 JIT consumer.
 *
 * Shared physical-memory wire format deliberately byte-addressed;
 * the producer is AArch64 little endian, native EMU68 is BIG endian.
 * Backend is not wired to the physical RP1 PCIe controller in v1.29.
 */
#ifndef PI5_USB_MOUSE_TRANSPORT_V129_H
#define PI5_USB_MOUSE_TRANSPORT_V129_H
#include <stdint.h>
#include <stddef.h>
#define PI5_U129_MOUSE_WIRE_BYTES 32u
#define PI5_U129_MOUSE_MAGIC_0 'M'
#define PI5_U129_MOUSE_MAGIC_1 '5'
typedef struct { volatile uint8_t bytes[PI5_U129_MOUSE_WIRE_BYTES]; }
     pi5_mouse_wire_v129_t;
typedef struct {
  uint32_t sequence;
  uint8_t buttons;
  int8_t dx,dy;
  int8_t wheel;
} pi5_mouse_event_v129_t;

/* Producer calls this ONLY after a REAL physical HID interrupt-IN
 * transfer has completed. Does not generate synthetic motion or force
 * Amiga button states. 0 success, negative bad packet.
 */
int pi5_mouse_wire_publish_v129(pi5_mouse_wire_v129_t *wire,
 uint32_t sequence,const uint8_t *report,size_t length,int8_t wheel);
/* Consume at most once per strictly increasing sequence; returns 1
 * only for a genuinely new report with valid version, sequence
 * and checksum, 0 for no new packet, <0 for invalid wire data.
 * Caller then invokes original pi5_aga119_hid_mouse() on BE.
 */
int pi5_mouse_wire_consume_v129(const pi5_mouse_wire_v129_t *wire,
 uint32_t *last_sequence,pi5_mouse_event_v129_t *event);
#endif
