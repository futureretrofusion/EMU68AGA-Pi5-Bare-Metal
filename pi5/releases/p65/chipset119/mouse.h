/* SPDX-License-Identifier: MIT
 * Pi5-only USB HID boot-mouse report -> classic Amiga quadrature/state.
 * This is the guest input adapter; RP1 USB enumeration is separate.
 */
#ifndef PI5_BOOT_MOUSE_H
#define PI5_BOOT_MOUSE_H
#include <stdint.h>
#include <stddef.h>
typedef struct pi5_mouse {
    uint8_t x_counter,y_counter;
    uint8_t left,right,middle;
    uint32_t packets,movement_events,button_events,bad_reports;
} pi5_mouse_t;
void pi5_mouse_reset(pi5_mouse_t *m);
int pi5_mouse_boot_report(pi5_mouse_t *m,const uint8_t *data,size_t count);
uint16_t pi5_mouse_joy0dat(const pi5_mouse_t *m);
uint8_t pi5_mouse_ciaa_pra(const pi5_mouse_t *m,uint8_t previous);
uint16_t pi5_mouse_potgor(const pi5_mouse_t *m,uint16_t previous);
#endif
