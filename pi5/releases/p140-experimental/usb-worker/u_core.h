/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef U_CORE_H
#define U_CORE_H
#include <stdint.h>
/* what the platform provides */
extern void u_idle(void);                                    /* called very often: fan, watchdogs */
extern int  u_out_mouse(uint8_t buttons,int dx,int dy);      /* 1 taken, 0 full */
extern int  u_out_keys(const uint8_t report[8]);             /* merged boot report: 1 taken, 0 full */
extern int  u_out_wheel(int up);                             /* 1 taken */
/* the stack */
void u_core_start(const uintptr_t base[2],const uint8_t present[2]);
void u_core_poll(void);
struct u_stats { uint32_t port_events[2],portsc[2],err[2],devs[2],kbd,mouse,wheel,pad,midi_in,midi_out; uint32_t pad_id; uint8_t raw[8],rawlen,nmouse,nkbd,npad,nmidi,ndisk; };
extern struct u_stats u_st;
extern char u_text[8][64];                                   /* what is plugged in, for the screen */
extern volatile uint32_t h6_pad_port[2];
/* MIDI bytes to and from the Amiga's serial port */
#define MIDI_PAGE 0x02601000u
#define FRUM_PAGE 0x02780000u
extern volatile uint8_t *u_midi; extern volatile uint32_t *u_frum;
#endif
