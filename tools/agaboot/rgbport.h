/* agaboot - the game's picture on the Amiga's own RGB port (rgbport.c).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef AGABOOT_RGBPORT_H
#define AGABOOT_RGBPORT_H

struct rgb_port {
    int mode;           /* 0 off, 1 HAM6 + HDMI as usual, 2 HAM6 only (HDMI black) */
    int size;           /* 0 384x286 (whole frame), 1 368x280, 2 352x272, 3 320x256 */
    int fps25;          /* 1: steady 25 a second; 0: as many as get through */
    int x, y;           /* picture right / down on the RGB monitor: lores pixels, lines */
};

void rgbport_load(struct rgb_port *p);
void rgbport_store(const struct rgb_port *p, int save);      /* ENV:, and ENVARC: when save */
int  rgbport_parse(const char *s, struct rgb_port *p);        /* words; returns how many it knew */
void rgbport_format(const struct rgb_port *p, char *buf);     /* at least 48 bytes */
void rgbport_entry(void);       /* sandbox entry, before the enter word: lend the chip RAM, send the words */
void rgbport_leave(void);       /* after the leave: free that chip RAM */
int  rgbport_window(void);      /* Chipset menu - RGB port */
int  rgbport_position(struct rgb_port *p);   /* the calibration frame on the RGB port; 1 when kept */

#endif
