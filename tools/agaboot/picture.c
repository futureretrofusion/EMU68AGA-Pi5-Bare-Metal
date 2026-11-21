/* agaboot - the AGA picture on HDMI: Chipset menu - RTG Image.
 *
 * Everything in ENV(ARC):AGA_ZOOM as words, e.g.
 * "640x256 SMOOTH 4:3 SCANLINES=0 X=4 Y=-2":
 *   size   FULL      the whole 800 x 286 overscan frame
 *          720x272   what a TV shows
 *          640x256   the standard screen
 *   look   SHARP     nearest neighbour: square pixels
 *          SMOOTH    the scaler's Mitchell-Netravali kernel
 *          TV        neighbouring pixels blended across, as composite video
 *                    mixed them, for games dithered for a TV (Virtual
 *                    Karting's grey road is red next to cyan)
 *   scale  4:3       the shape a real monitor gives (the default)
 *          INTEGER   that shape, a whole number of display lines a line
 *          FILL      the whole display
 *   SCANLINES=n      dark lines between the Amiga's: 0 off, 1-4 = 25-100%
 *   X= Y=  the picture right / down, in hires pixels and lines. The crop
 *          window moves the other way and never leaves the frame, so FULL
 *          has nowhere to go - RGB2RTG's model.
 * RGB2RTG's too, since 1.110:
 *   LACED=n          scanlines for interlaced screens shown woven, as above
 *   FLICKERFIX=ON|OFF  interlaced screens woven into one steady picture, or
 *                    a field at a time as the Amiga's own output shows them
 *   BRIGHTNESS=n     0 normal, 1-4 = 110, 120, 135, 150% - for scanlines,
 *                    which darken the picture
 *   BORDER=n         the TV border, 0 off or 1-10%: the picture that much
 *                    smaller on a TV that cuts the edges of 1080p off;
 *                    BORDERX= and BORDERY= set one direction each
 *   PAL | NTSC       the standard a game starts in - an NTSC game at its
 *                    60 Hz, framed as NTSC
 * A 1.103-1.106 AGA_ZOOM ("720x272 SHARP") reads the same - "TV" was an
 * undocumented name for the 720x272 size there; it is the look now. Scale and
 * scanlines came from RGB2RTG in 1.107.
 *
 * A game can have a picture of its own (picture_load_game): the same words in
 * ENV(ARC):AGA-PISTORM/Games/<its drawer's name>, which it gets instead of
 * AGA_ZOOM when it starts.
 *
 * RTG Image is a small window in RGB2RTG's style, applied as you pick.
 * Position... is RGB2RTG's calibration screen, drawn by the kernel here:
 * the desktop's native screens never reach HDMI on this machine.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <graphics/gfxbase.h>
#include <graphics/text.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/gadtools.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "picture.h"

#define AGA_CTRL  (*(volatile UWORD *)0xDFF1F2)
#define ZOOM_VAR  "AGA_ZOOM"
#define GAMES_DIR "AGA-PISTORM/Games/"

extern struct IntuitionBase *IntuitionBase;
extern struct GfxBase *GfxBase;
struct Library *GadToolsBase;

int  aga_active(void);                          /* agaboot.c: Lisa answers */
void kernel_boards(int *built, int *runs);      /* agaboot.c: which Pi it is for and runs on */

static const char *const size_words[3] = { "FULL", "720x272", "640x256" };
static const char *const look_words[3] = { "SHARP", "SMOOTH", "TV" };
static const char *const scale_words[3] = { "4:3", "INTEGER", "FILL" };

/* The kernel's crops (arm/aga_hvs.c zoom_rect): x, y, w, h in the 800 x 286
   frame. Only used for Position's limits. */
static const short crop[3][4] = { { 0, 0, 800, 286 }, { 74, 10, 720, 272 }, { 114, 18, 640, 256 } };

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void picture_default(struct aga_picture *p, int size)
{
    p->size = (size >= 0 && size <= 2) ? size : 0;
    p->look = 1;
    p->scale = 0;
    p->scan = 0;
    p->x = p->y = 0;
    p->lscan = 0;
    p->flicker = 1;
    p->bright = 0;
    p->bx = p->by = 0;
    p->ntsc = 0;
}

int picture_parse(const char *s, struct aga_picture *p)
{
    int known = 0;
    char w[24];
    while (s && *s) {
        int n = 0;
        while (*s == ' ' || *s == '\t' || *s == '\n') s++;
        while (*s && *s != ' ' && *s != '\t' && *s != '\n') {
            if (n < (int)sizeof w - 1) w[n++] = (*s >= 'a' && *s <= 'z') ? *s - 32 : *s;
            s++;
        }
        w[n] = 0;
        if (!n) break;
        known++;
        if (!strcmp(w, "FULL") || !strcmp(w, "800X286")) p->size = 0;
        else if (!strcmp(w, "720X272") || !strcmp(w, "OVERSCAN")) p->size = 1;
        else if (!strcmp(w, "640X256") || !strcmp(w, "STANDARD")) p->size = 2;
        else if (n == 1 && w[0] >= '0' && w[0] <= '2') p->size = w[0] - '0';
        else if (!strcmp(w, "SHARP")) p->look = 0;
        else if (!strcmp(w, "SMOOTH")) p->look = 1;
        else if (!strcmp(w, "TV")) p->look = 2;
        else if (!strcmp(w, "4:3") || !strcmp(w, "ASPECT")) p->scale = 0;
        else if (!strcmp(w, "INTEGER")) p->scale = 1;
        else if (!strcmp(w, "FILL")) p->scale = 2;
        else if (!strncmp(w, "SCANLINES=", 10)) p->scan = clamp(atoi(w + 10), 0, 4);
        else if (!strncmp(w, "LACED=", 6)) p->lscan = clamp(atoi(w + 6), 0, 4);
        else if (!strcmp(w, "FLICKERFIX") || !strcmp(w, "FLICKERFIX=ON")) p->flicker = 1;
        else if (!strcmp(w, "FLICKERFIX=OFF")) p->flicker = 0;
        else if (!strncmp(w, "BRIGHTNESS=", 11)) p->bright = clamp(atoi(w + 11), 0, 4);
        else if (!strncmp(w, "BORDER=", 7)) p->bx = p->by = clamp(atoi(w + 7), 0, 10);
        else if (!strncmp(w, "BORDERX=", 8)) p->bx = clamp(atoi(w + 8), 0, 10);
        else if (!strncmp(w, "BORDERY=", 8)) p->by = clamp(atoi(w + 8), 0, 10);
        else if (!strcmp(w, "PAL")) p->ntsc = 0;
        else if (!strcmp(w, "NTSC")) p->ntsc = 1;
        else if (!strncmp(w, "X=", 2)) p->x = atoi(w + 2);
        else if (!strncmp(w, "Y=", 2)) p->y = atoi(w + 2);
        else known--;
    }
    return known;
}

void picture_format(const struct aga_picture *p, char *buf)
{
    sprintf(buf, "%s %s %s SCANLINES=%d LACED=%d FLICKERFIX=%s BRIGHTNESS=%d BORDERX=%d BORDERY=%d %s X=%d Y=%d",
            size_words[p->size], look_words[p->look], scale_words[p->scale], p->scan, p->lscan,
            p->flicker ? "ON" : "OFF", p->bright, p->bx, p->by, p->ntsc ? "NTSC" : "PAL", p->x, p->y);
}

/* These buffers and RTG Image's state are static, NOT on the stack: the
   Chipset menu runs agaboot with 4096 bytes of it, and 1.110's window put
   enough on there to overrun and freeze the damn machine (Intuition,
   GadTools and Picasso96 eat most of it just opening a window). agaboot runs
   one command at a time - none of this is re-entered. */
void picture_load(struct aga_picture *p, int size_default)
{
    static char v[PICTURE_TEXT];
    picture_default(p, size_default);
    if (GetVar((STRPTR)ZOOM_VAR, (STRPTR)v, sizeof v, 0) > 0) picture_parse(v, p);
}

void picture_store(const struct aga_picture *p, int save)
{
    static char v[PICTURE_TEXT];
    picture_format(p, v);
    SetVar((STRPTR)ZOOM_VAR, (STRPTR)v, -1, GVF_GLOBAL_ONLY | (save ? GVF_SAVE_VAR : 0));
}

/* ---- one game's own picture -------------------------------------------------
   ENV:AGA-PISTORM/Games/<key>, and ENVARC: when saved. SetVar makes no damn
   drawers, so they get made first; one that is there already is fine. */
static void game_var(const char *key, char *name)
{
    strcpy(name, GAMES_DIR);
    strncat(name, key, 30);
}

int picture_load_game(struct aga_picture *p, const char *key)
{
    static char name[64], v[PICTURE_TEXT];
    if (!key || !key[0]) return 0;
    game_var(key, name);
    if (GetVar((STRPTR)name, (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) <= 0) return 0;
    picture_default(p, 0);
    picture_parse(v, p);
    return 1;
}

static void make_drawer(const char *path)
{
    BPTR l = CreateDir((STRPTR)path);
    if (l) UnLock(l);
}

int picture_store_game(const struct aga_picture *p, const char *key, int save)
{
    static char name[64], v[PICTURE_TEXT];
    if (!key || !key[0]) return 0;
    make_drawer("ENV:AGA-PISTORM");
    make_drawer("ENV:AGA-PISTORM/Games");
    if (save) {
        make_drawer("ENVARC:AGA-PISTORM");
        make_drawer("ENVARC:AGA-PISTORM/Games");
    }
    game_var(key, name);
    picture_format(p, v);
    return SetVar((STRPTR)name, (STRPTR)v, -1, GVF_GLOBAL_ONLY | (save ? GVF_SAVE_VAR : 0)) != 0;
}

void picture_forget_game(const char *key)
{
    static char name[64];
    if (!key || !key[0]) return;
    game_var(key, name);
    DeleteVar((STRPTR)name, GVF_GLOBAL_ONLY);
    DeleteVar((STRPTR)name, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
}

/* ---- the TV border on the RTG desktop -----------------------------------------
   The kernel shrinks a game's picture itself; the desktop belongs to
   VideoCore.card, and 1.110's card (same as RGB2RTG's) takes VCMD_SET_BORDER
   at its "VideoCore" port - RTG screen, pointer and overlays that much
   smaller, centred. The card only takes a message when mn_Length matches its
   struct VC4Msg (its src/messages.h), so the layout here has to match, damn
   it: 66 bytes, GetKernel the largest of the union. Ask first with
   VCMD_GET_CAPS: a card without the border does not know the command. */
struct vc_msg {
    struct Message msg;
    ULONG cmd;
    union {
        struct { UBYTE kernel; ULONG b; ULONG c; WORD kernel_val[16]; } GetKernel;
        struct { ULONG caps; } GetCaps;
        struct { UBYTE x, y; } SetBorder;
    } u;
};
typedef char vc_msg_is_66_bytes[sizeof(struct vc_msg) == 66 ? 1 : -1];
#define VCMD_GET_CAPS    9
#define VCMD_SET_BORDER  12
#define VC4CAP_BORDER    (1UL << 5)

int picture_border_desktop(int bx, int by)
{
    struct MsgPort *reply = CreateMsgPort();
    struct vc_msg m;
    int ok = 0;
    if (!reply) return 0;
    for (int step = 0; step < 2; step++) {
        memset(&m, 0, sizeof m);
        m.msg.mn_ReplyPort = reply;
        m.msg.mn_Length = sizeof m;
        m.cmd = step ? VCMD_SET_BORDER : VCMD_GET_CAPS;
        m.u.SetBorder.x = (UBYTE)clamp(bx, 0, 10);
        m.u.SetBorder.y = (UBYTE)clamp(by, 0, 10);
        if (!step) m.u.GetCaps.caps = 0;
        Forbid();
        struct MsgPort *vc = FindPort((STRPTR)"VideoCore");
        if (vc) PutMsg(vc, &m.msg);
        Permit();
        if (!vc) break;                          /* no card running */
        WaitPort(reply);
        GetMsg(reply);
        if (!step && !(m.u.GetCaps.caps & VC4CAP_BORDER)) break;   /* a card without it */
        if (step) ok = 1;
    }
    DeleteMsgPort(reply);
    return ok;
}

/* Order matters. $590N first - size and, for a kernel before 1.107, sharp or
   not - then look, scale and scanlines, then position. A kernel before 1.107
   ignores everything after $590N, one before 1.110 the last six. $5910/1 is
   for the NEXT game: it lands when the sandbox is entered. */
void picture_words(const struct aga_picture *p)
{
    AGA_CTRL = (UWORD)(0x5900 | p->size | (p->look == 0 ? 8 : 0));
    AGA_CTRL = (UWORD)(0x5920 | p->look);
    AGA_CTRL = (UWORD)(0x5970 | p->scale);
    AGA_CTRL = (UWORD)(0x5980 | p->scan);
    AGA_CTRL = (UWORD)(0x5700 | (UBYTE)p->x);
    AGA_CTRL = (UWORD)(0x5600 | (UBYTE)p->y);
    AGA_CTRL = (UWORD)(0x59B0 | p->bx);
    AGA_CTRL = (UWORD)(0x59C0 | p->by);
    AGA_CTRL = (UWORD)(0x59D0 | (p->flicker ? 1 : 0));
    AGA_CTRL = (UWORD)(0x59E0 | p->lscan);
    AGA_CTRL = (UWORD)(0x59F0 | p->bright);
    AGA_CTRL = (UWORD)(0x5910 | (p->ntsc ? 1 : 0));
}

void picture_send(const struct aga_picture *p)
{
    Disable();
    picture_words(p);
    Enable();
}

/* the libraries a window needs; each call closes only what it opened */
struct libs { int intui, gfx, gt; };
static int libs_open(struct libs *l, int gadtools)
{
    memset(l, 0, sizeof *l);
    if (!IntuitionBase && (IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37))) l->intui = 1;
    if (!GfxBase && (GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37))) l->gfx = 1;
    if (gadtools && !GadToolsBase && (GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37))) l->gt = 1;
    return IntuitionBase && GfxBase && (!gadtools || GadToolsBase);
}
static void libs_close(struct libs *l)
{
    if (l->gt)    { CloseLibrary(GadToolsBase); GadToolsBase = NULL; }
    if (l->gfx)   { CloseLibrary((struct Library *)GfxBase); GfxBase = NULL; }
    if (l->intui) { CloseLibrary((struct Library *)IntuitionBase); IntuitionBase = NULL; }
}

static LONG say(struct Window *w, const char *text, const char *buttons)
{
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"AGA-PISTORM - RTG Image",
                             (UBYTE *)text, (UBYTE *)buttons };
    return EasyRequestArgs(w, &es, NULL, NULL);
}

/* ---- Position... ------------------------------------------------------------
   RGB2RTG's Position screen. The kernel draws the calibration pattern where a
   standard PAL screen lands in the frame and puts it on HDMI in the desktop's
   place ($5931); a borderless window over the whole desktop, which nobody can
   see meanwhile, takes the keys and the damn mouse. Left-button drag moves the
   picture with the pointer; so do the cursor keys, W A S D and keypad 8 4 6 2
   (two hires pixels or a line; Shift: sixteen or eight). Right button or
   Return keeps it, Esc puts it back. With the sandbox up (System wide) the
   kernel draws nothing and the desktop itself moves. Returns 1 when kept:
   p->x and p->y are the new position then. */
static const char *const pos_text[] = {
    "AGA-PISTORM - picture position",
    "",
    "HDMI shows the calibration frame now, where a standard screen lands.",
    "Drag it with the mouse - or cursor keys, W A S D, keypad 8 4 6 2 (Shift: bigger steps).",
    "Right mouse button or Return keeps it, Esc puts it back.",
};

int picture_position(struct aga_picture *p)
{
    struct libs l;
    struct aga_picture live = *p;
    struct Screen *scr = NULL;
    struct Window *win = NULL;
    int kept = 0, built, runs;

    if (!libs_open(&l, 0)) { libs_close(&l); return 0; }
    kernel_boards(&built, &runs);
    if (!built) {
        say(NULL, "This machine is not running the AGA-PISTORM kernel,\nso there is no picture to position.", "OK");
        goto out;
    }
    if (live.size == 0) {
        say(NULL, "Full frame shows the whole picture:\nthere is nothing to move.\n\n"
                  "Pick 720 x 272 or 640 x 256 first.", "OK");
        goto out;
    }
    int live_desktop = aga_active();       /* the emulated chipset has the desktop */
    if (say(NULL, live_desktop
            ? "The emulated chipset is showing the desktop,\nso the picture itself moves.\n\n"
              "Drag it with the mouse, or use the cursor keys,\nW A S D or keypad 8 4 6 2 (Shift: bigger steps).\n"
              "Right mouse button or Return keeps it,\nEsc puts it back."
            : "HDMI will show a calibration frame instead of\nthe desktop: the border of a standard screen,\n"
              "with the offsets in the middle.\n\n"
              "Drag it with the mouse, or use the cursor keys,\nW A S D or keypad 8 4 6 2 (Shift: bigger steps).\n"
              "Right mouse button or Return keeps it,\nEsc puts it back.",
            "Start|Cancel") != 1)
        goto out;

    const short *c = crop[live.size];
    int xmin = c[0] - (800 - c[2]), xmax = c[0], ymin = c[1] - (286 - c[3]), ymax = c[1];
    if (!(scr = LockPubScreen(NULL))) goto out;
    win = OpenWindowTags(NULL, WA_PubScreen, (ULONG)scr, WA_Left, 0, WA_Top, 0,
                         WA_Width, scr->Width, WA_Height, scr->Height,
                         WA_Borderless, TRUE, WA_Activate, TRUE, WA_RMBTrap, TRUE, WA_ReportMouse, TRUE,
                         WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE, TAG_DONE);
    if (!win) goto out;
    {   /* the same words on the desktop, for whoever can see it */
        struct RastPort *rp = win->RPort;
        int th = rp->TxHeight + 4, n = sizeof pos_text / sizeof pos_text[0];
        int y = (scr->Height - n * th) / 2 + rp->TxBaseline;
        SetRast(rp, 0);
        SetAPen(rp, 1);
        for (int i = 0; i < n; i++, y += th) {
            int w = TextLength(rp, (STRPTR)pos_text[i], strlen(pos_text[i]));
            Move(rp, (scr->Width - w) / 2, y);
            Text(rp, (STRPTR)pos_text[i], strlen(pos_text[i]));
        }
    }
    /* A drag follows the pointer: the kernel fits the crop to the display at
       one scale for both axes, a line counting two rows (aga_hvs.c fit), and
       treats the desktop as the display's size. */
    ULONG sx16 = ((ULONG)c[2] << 16) / scr->Width, sy16 = ((ULONG)c[3] << 17) / scr->Height;
    ULONG s16 = sx16 > sy16 ? sx16 : sy16;              /* frame pixels per desktop pixel, 16.16 */

    if (live.x < xmin) live.x = xmin;
    if (live.x > xmax) live.x = xmax;
    if (live.y < ymin) live.y = ymin;
    if (live.y > ymax) live.y = ymax;
    live.x = live.x / 2 * 2;
    Disable();
    picture_words(&live);
    if (!live_desktop) AGA_CTRL = 0x5931;
    Enable();

    int drag = 0, mx0 = 0, my0 = 0, x0 = 0, y0 = 0, ax = live.x, ay = live.y;
    for (int done = 0; !done; ) {
        WaitPort(win->UserPort);
        struct IntuiMessage *m;
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            ULONG cls = m->Class;
            UWORD code = m->Code, qual = m->Qualifier;
            WORD mx = m->MouseX, my = m->MouseY;
            ReplyMsg((struct Message *)m);
            if (cls == IDCMP_MOUSEBUTTONS) {
                if (code == SELECTDOWN) { drag = 1; mx0 = mx; my0 = my; x0 = live.x; y0 = live.y; }
                else if (code == SELECTUP) drag = 0;
                else if (code == MENUDOWN) { kept = 1; done = 1; }
            } else if (cls == IDCMP_MOUSEMOVE) {
                if (drag) {
                    live.x = x0 + (int)(((LONG)(mx - mx0) * (LONG)s16) >> 16);
                    live.y = y0 + (int)(((LONG)(my - my0) * (LONG)s16) >> 17);
                }
            } else if (cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX)) {
                int big = (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
                if (code == 0x44 || code == 0x43) { kept = 1; done = 1; }                         /* Return, Enter */
                if (code == 0x45) done = 1;                                                       /* Esc */
                if (code == 0x4C || code == 0x11 || code == 0x3E) live.y -= big ? 8 : 1;          /* up, W, pad 8 */
                if (code == 0x4D || code == 0x21 || code == 0x1E) live.y += big ? 8 : 1;          /* down, S, pad 2 */
                if (code == 0x4E || code == 0x22 || code == 0x2F) live.x += big ? 16 : 2;         /* right, D, pad 6 */
                if (code == 0x4F || code == 0x20 || code == 0x2D) live.x -= big ? 16 : 2;         /* left, A, pad 4 */
            }
        }
        /* once per batch: a drag sends many moves */
        if (live.x < xmin) live.x = xmin;
        if (live.x > xmax) live.x = xmax;
        if (live.y < ymin) live.y = ymin;
        if (live.y > ymax) live.y = ymax;
        live.x = live.x / 2 * 2;                    /* the kernel's steps: one lores pixel */
        if (!done && (live.x != ax || live.y != ay)) {
            Disable();
            AGA_CTRL = (UWORD)(0x5700 | (UBYTE)live.x);
            AGA_CTRL = (UWORD)(0x5600 | (UBYTE)live.y);
            Enable();
            ax = live.x;
            ay = live.y;
        }
    }
    if (!live_desktop) { Disable(); AGA_CTRL = 0x5930; Enable(); }
    if (kept) { p->x = live.x; p->y = live.y; }
out:
    if (win) CloseWindow(win);
    if (scr) UnlockPubScreen(NULL, scr);
    picture_send(p);                     /* the picture as kept, or as it was */
    libs_close(&l);
    return kept;
}

/* ---- RTG Image ----------------------------------------------------------------
   Every setting as a cycle gadget, applied as you pick; Position...; Save
   (ENVARC:, for good), Use (ENV:, until the next reboot) or Cancel. This is
   the picture games get; on the desktop nothing shows until a game starts or
   the Position screen is up.

   "Settings for" picks what the window edits: all games (AGA_ZOOM), or the
   game started last - its own picture, which it then gets instead. Save and
   Use keep whichever of the two was changed; Remove drops the game's own
   picture so it gets the all-games one again. */
enum { G_TARGET = 1, G_SIZE, G_LOOK, G_SCALE, G_SCAN, G_LSCAN, G_FLICKER, G_BRIGHT, G_BORDER, G_VIDEO,
       G_POS, G_REMOVE, G_SAVE, G_USE, G_CANCEL };
#define N_CYCLES 10

static int widest(struct RastPort *rp, const char *const *s)
{
    int w = 0;
    for (; *s; s++) {
        int t = TextLength(rp, (STRPTR)*s, strlen(*s));
        if (t > w) w = t;
    }
    return w;
}

/* the cycles' positions for a picture (index 0, the target, is not one) */
static void cycles_of(const struct aga_picture *p, int *v)
{
    int b = p->bx > p->by ? p->bx : p->by;
    v[1] = p->size; v[2] = p->look; v[3] = p->scale; v[4] = p->scan; v[5] = p->lscan;
    v[6] = p->flicker ? 0 : 1; v[7] = p->bright; v[8] = (b + 1) / 2; v[9] = p->ntsc ? 1 : 0;
}

int picture_window(void)
{
    static const char *const size_names[] = { "Full frame 800 x 286", "720 x 272", "640 x 256", NULL };
    static const char *const look_names[] = { "Sharp", "Smooth", "TV", NULL };
    static const char *const scale_names[] = { "4:3", "Integer", "Fill screen", NULL };
    static const char *const scan_names[] = { "Off", "25%", "50%", "75%", "100%", NULL };
    static const char *const flicker_names[] = { "On", "Off", NULL };
    static const char *const bright_names[] = { "Normal", "110%", "120%", "135%", "150%", NULL };
    static const char *const border_names[] = { "Off", "2%", "4%", "6%", "8%", "10%", NULL };
    static const char *const video_names[] = { "PAL", "NTSC", NULL };
    static const char *const labels[] = { "Settings for", "Size", "Look", "Scale", "Scanlines", "Interlaced",
                                          "Flicker fixer", "Brightness", "TV border", "Video", NULL };
    static const char *const buttons[] = { "Remove", "Save", "Use", "Cancel", NULL };
    static char game[32];
    static const char *target_names[3];            /* static: see picture_load */
    static struct aga_picture orig, pic[2];
    static struct Gadget *cyc[N_CYCLES];
    static int active[N_CYCLES];
    static struct NewGadget ng;
    static const char *const *const names[N_CYCLES] = { target_names, size_names, look_names, scale_names,
                                                        scan_names, scan_names, flicker_names, bright_names,
                                                        border_names, video_names };
    struct libs l;
    int target = 0, touched[2] = { 0, 0 };
    struct Screen *scr = NULL;
    APTR vi = NULL;
    struct Gadget *glist = NULL, *g, *remove = NULL;
    struct Window *win = NULL;
    int rc = 20;

    target_names[0] = "All games";
    target_names[1] = target_names[2] = NULL;
    if (!libs_open(&l, 1)) goto out;
    picture_load(&orig, 0);              /* games get FULL when nothing is saved */
    pic[0] = orig;
    pic[1] = orig;
    game[0] = 0;
    if (GetVar((STRPTR)LASTGAME_VAR, (STRPTR)game, sizeof game, GVF_GLOBAL_ONLY) > 0 && game[0]) {
        target_names[1] = game;
        picture_load_game(&pic[1], game);   /* its own, or all games' to start from */
    }
    if (!(scr = LockPubScreen(NULL))) goto out;
    if (!(vi = GetVisualInfo(scr, TAG_DONE))) goto out;

    struct RastPort *srp = &scr->RastPort;
    int fh = scr->Font->ta_YSize;
    int lw = widest(srp, labels) + 12;
    int cw = 0, t;
    for (int i = 0; i < N_CYCLES; i++) if ((t = widest(srp, names[i])) > cw) cw = t;
    cw += 40;                            /* the cycle glyph */
    int bw = widest(srp, buttons) + 24;
    int gh = fh + 6, gap = 4;
    int left = scr->WBorLeft + 12, top = scr->WBorTop + fh + 1 + 10;
    int iw = lw + cw + 24;
    if (4 * bw + 3 * 12 + 24 > iw) iw = 4 * bw + 3 * 12 + 24;

    memset(&ng, 0, sizeof ng);
    ng.ng_TextAttr = scr->Font;
    ng.ng_VisualInfo = vi;
    ng.ng_Height = gh;
    g = CreateContext(&glist);
    cycles_of(&pic[0], active);
    active[0] = 0;
    for (int i = 0; i < N_CYCLES; i++) {
        ng.ng_LeftEdge = left + lw;
        ng.ng_TopEdge = top + i * (gh + gap) + (i ? 6 : 0);    /* the target a little apart */
        ng.ng_Width = cw;
        ng.ng_GadgetText = (UBYTE *)labels[i];
        ng.ng_GadgetID = G_TARGET + i;
        ng.ng_Flags = PLACETEXT_LEFT;
        g = cyc[i] = CreateGadget(CYCLE_KIND, g, &ng, GTCY_Labels, (ULONG)names[i], GTCY_Active, active[i], TAG_DONE);
    }
    ng.ng_LeftEdge = left + lw;
    ng.ng_TopEdge = top + N_CYCLES * (gh + gap) + 6;
    ng.ng_Width = cw;
    ng.ng_GadgetText = (UBYTE *)"Position...";
    ng.ng_GadgetID = G_POS;
    ng.ng_Flags = PLACETEXT_IN;
    g = CreateGadget(BUTTON_KIND, g, &ng, TAG_DONE);
    int by = top + (N_CYCLES + 1) * (gh + gap) + 16;
    int step = (iw - 24 - bw) / 3;
    for (int i = 0; i < 4; i++) {
        ng.ng_LeftEdge = left + i * step;
        ng.ng_TopEdge = by;
        ng.ng_Width = bw;
        ng.ng_GadgetText = (UBYTE *)buttons[i];
        ng.ng_GadgetID = G_REMOVE + i;
        ng.ng_Flags = PLACETEXT_IN;
        g = CreateGadget(BUTTON_KIND, g, &ng, GA_Disabled, i == 0, TAG_DONE);
        if (i == 0) remove = g;
    }
    if (!g) goto out;

    int ih = by + gh + 10 - (scr->WBorTop + fh + 1);
    win = OpenWindowTags(NULL,
        WA_PubScreen, (ULONG)scr,
        WA_Title, (ULONG)"AGA-PISTORM - RTG Image",
        WA_Gadgets, (ULONG)glist,
        WA_InnerWidth, iw, WA_InnerHeight, ih,
        WA_Left, scr->Width > iw ? (scr->Width - iw) / 2 : 0,
        WA_Top, scr->Height > ih ? (scr->Height - ih) / 2 : 0,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
        WA_Activate, TRUE, WA_AutoAdjust, TRUE,
        WA_IDCMP, CYCLEIDCMP | BUTTONIDCMP | IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW,
        TAG_DONE);
    if (!win) goto out;
    GT_RefreshWindow(win, NULL);

    for (int done = 0; !done; ) {
        WaitPort(win->UserPort);
        struct IntuiMessage *m;
        while (!done && (m = GT_GetIMsg(win->UserPort))) {
            ULONG cls = m->Class;
            UWORD code = m->Code;
            struct Gadget *gad = (struct Gadget *)m->IAddress;
            GT_ReplyIMsg(m);
            struct aga_picture *cur = &pic[target];
            if (cls == IDCMP_REFRESHWINDOW) {
                GT_BeginRefresh(win);
                GT_EndRefresh(win, TRUE);
            } else if (cls == IDCMP_CLOSEWINDOW) {
                picture_send(&orig);
                picture_border_desktop(orig.bx, orig.by);
                done = 1;
            } else if (cls == IDCMP_GADGETUP) {
                int id = gad->GadgetID, changed = 1;
                switch (id) {
                case G_TARGET:
                    target = code ? 1 : 0;
                    cur = &pic[target];
                    cycles_of(cur, active);
                    for (int i = 1; i < N_CYCLES; i++)
                        GT_SetGadgetAttrs(cyc[i], win, NULL, GTCY_Active, active[i], TAG_DONE);
                    GT_SetGadgetAttrs(remove, win, NULL, GA_Disabled, target == 0, TAG_DONE);
                    picture_send(cur);
                    changed = 0;
                    break;
                case G_SIZE:    cur->size = code; break;
                case G_LOOK:    cur->look = code; break;
                case G_SCALE:   cur->scale = code; break;
                case G_SCAN:    cur->scan = code; break;
                case G_LSCAN:   cur->lscan = code; break;
                case G_FLICKER: cur->flicker = code == 0; break;
                case G_BRIGHT:  cur->bright = code; break;
                case G_BORDER:
                    cur->bx = cur->by = code * 2;
                    if (target == 0) picture_border_desktop(cur->bx, cur->by);   /* the desktop is all games' */
                    break;
                case G_VIDEO:   cur->ntsc = code == 1; break;
                case G_POS:     changed = picture_position(cur); break;
                case G_REMOVE:
                    /* the game gets the all-games picture again */
                    picture_forget_game(game);
                    pic[1] = pic[0];
                    touched[1] = 0;
                    target = 0;
                    GT_SetGadgetAttrs(cyc[0], win, NULL, GTCY_Active, 0, TAG_DONE);
                    cycles_of(&pic[0], active);
                    for (int i = 1; i < N_CYCLES; i++)
                        GT_SetGadgetAttrs(cyc[i], win, NULL, GTCY_Active, active[i], TAG_DONE);
                    GT_SetGadgetAttrs(remove, win, NULL, GA_Disabled, TRUE, TAG_DONE);
                    changed = 0;
                    break;
                case G_SAVE:
                case G_USE: {
                    int save = id == G_SAVE;
                    if (touched[0] || target == 0) picture_store(&pic[0], save);
                    if (game[0] && (touched[1] || target == 1)) picture_store_game(&pic[1], game, save);
                    picture_send(&pic[0]);       /* the desktop's own until a game starts */
                    picture_border_desktop(pic[0].bx, pic[0].by);
                    done = 1;
                    changed = 0;
                    break;
                }
                case G_CANCEL:
                    picture_send(&orig);
                    picture_border_desktop(orig.bx, orig.by);
                    done = 1;
                    changed = 0;
                    break;
                default: changed = 0; break;
                }
                if (changed) {
                    touched[target] = 1;
                    picture_send(&pic[target]);
                }
            }
        }
    }
    rc = 0;
out:
    if (win) CloseWindow(win);
    if (glist) FreeGadgets(glist);
    if (vi) FreeVisualInfo(vi);
    if (scr) UnlockPubScreen(NULL, scr);
    libs_close(&l);
    return rc;
}
