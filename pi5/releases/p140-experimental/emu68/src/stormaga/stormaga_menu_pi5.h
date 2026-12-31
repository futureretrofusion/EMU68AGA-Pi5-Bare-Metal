/* SPDX-License-Identifier: GPL-2.0-only
 * P132: the settings menu of the Pi 3/4 builds on the Pi 5 (stormaga_menu_pi5.c). */
#ifndef STORMAGA_MENU_PI5_H
#define STORMAGA_MENU_PI5_H
#include <stdint.h>
struct M68KState;
/* ---- CPU2, the chipset's core */
int  frf5_key(uint8_t raw);                     /* a raw key from USB; 1: not for the Amiga */
int  frf5_mouse(int dx,int dy,unsigned buttons);/* 1: not for the Amiga */
void frf5_menu_toggle(void);
void frf5_service(void);                        /* now and then, no lock held: draws, reads USB files, switches off */
extern volatile int frf_paused;
/* ---- what CPU3 lays over a finished row of the picture */
struct frf5_view { const uint8_t *px; uint32_t w,h,x,y,sx,sy; uint8_t glass,on; };
struct frf5_over { struct frf5_view v[2]; int ptr_x,ptr_y; uint32_t ptr_scale; };
void frf5_over_take(struct frf5_over *o);       /* CPU3, at the start of a frame */
int  frf5_over_row(const struct frf5_over *o,uint32_t *row,uint32_t w,uint32_t y);   /* 1: something changed */
int  frf5_menu_is_open(void);
int  frf5_busy(void);                           /* the menu wants its share of CPU2 */
/* ---- CPU0, between two 68k instructions */
int  frf5_main_service(struct M68KState *ctx);  /* 1: reset the Amiga now */
void frf5_reset_apply(void);                    /* on the way through a reset: another ROM, another machine */
void frf5_strap(void);                          /* Kickstart is about to choose its drive */
/* ---- ps_stormaga_protocol.c */
extern uint32_t stormaga_chip_bytes_p132;
void stormaga_kick68_p132(void);                /* the 68k's core comes to its main loop */
int  stormaga_set_machine_p132(int chipset,int ntsc,uint32_t chip);   /* CPU0, in a reset */
int  stormaga_is_ntsc_p132(void);
uint8_t *stormaga_chip_p132(void);
int  stormaga_disk_insert_p132(int drive,const uint8_t *adf,uint32_t size);
void stormaga_disk_eject_p132(int drive);
int  stormaga_disk_state_p132(int drive);       /* bit 0 a disk is in, bit 1 written to and not saved */
void stormaga_gamma_p132(int g);
/* ---- the picture (stormaga_pi5_video_blit.c, stormaga_hdmi_pi5.c, stormaga_hdmi_audio_pi5.c) */
enum { PV_LOOK,PV_SCALE,PV_SIZE,PV_SCAN,PV_SHAPE,PV_SOFTH,PV_SOFTV,PV_MASK,PV_BRIGHT };
int  stormaga_picture_get_p132(int what);
void stormaga_picture_set_p132(int what,int value);
int  stormaga_hdmi_size_p132(uint32_t *w,uint32_t *h,uint32_t *disp_w,uint32_t *disp_h);   /* 0: no picture */
int  stormaga_hdmi_rtg_p132(void);
int  stormaga_hdmi_window_only_p140(void);     /* over a Picasso96 screen only the window's rectangle shows */
extern volatile uint32_t p130_frames;
extern volatile int stormaga_audio_gain_p132;   /* percent */
#endif
