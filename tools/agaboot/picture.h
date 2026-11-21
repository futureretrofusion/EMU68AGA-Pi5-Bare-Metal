/* agaboot - AGA picture on HDMI (picture.c): size, look, scale, scanlines,
 * position, and since 1.110 the flicker fixer, interlaced scanlines,
 * brightness, TV border and PAL/NTSC start - for all games, or one game.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef AGABOOT_PICTURE_H
#define AGABOOT_PICTURE_H

struct aga_picture {
    int size;       /* 0 FULL (800 x 286), 1 720x272, 2 640x256 */
    int look;       /* 0 SHARP, 1 SMOOTH, 2 TV */
    int scale;      /* 0 4:3, 1 INTEGER, 2 FILL */
    int scan;       /* scanlines: 0 off, 1-4 = 25% to 100% dark */
    int x, y;       /* the picture right / down: hires pixels, lines */
    int lscan;      /* scanlines for interlaced screens shown woven, as scan */
    int flicker;    /* the flicker fixer: 1 on (the default), 0 off */
    int bright;     /* brightness: 0 normal, 1-4 = 110, 120, 135, 150% */
    int bx, by;     /* the TV border across / down: 0 off, 1-10% */
    int ntsc;       /* the standard games start in: 0 PAL, 1 NTSC */
};

#define PICTURE_TEXT 200     /* picture_format's buffer, at least */

void picture_default(struct aga_picture *p, int size);
int  picture_parse(const char *s, struct aga_picture *p);      /* words understood; 0 = none */
void picture_format(const struct aga_picture *p, char *buf);   /* at least PICTURE_TEXT bytes */
void picture_load(struct aga_picture *p, int size_default);    /* defaults, then ENV:AGA_ZOOM */
void picture_store(const struct aga_picture *p, int save);     /* ENV:, and ENVARC: when save */
void picture_words(const struct aga_picture *p);               /* the control words, caller Disable()s */
void picture_send(const struct aga_picture *p);                /* the same, Disable()d here */
int  picture_window(void);                                      /* Chipset menu - RTG Image */
int  picture_border_desktop(int bx, int by);                    /* the TV border on the RTG desktop: 1 if the card took it */
int  picture_position(struct aga_picture *p);                   /* Position...: 1 when kept */

/* One game's own picture, kept as ENV(ARC):AGA-PISTORM/Games/<key>. The key
   is the drawer the game starts in; a game with one gets it instead of
   AGA_ZOOM. */
int  picture_load_game(struct aga_picture *p, const char *key); /* 1 if the game has its own */
int  picture_store_game(const struct aga_picture *p, const char *key, int save);
void picture_forget_game(const char *key);
#define LASTGAME_VAR "AGA_LASTGAME"  /* ENV: the key of the game started last */

#endif
