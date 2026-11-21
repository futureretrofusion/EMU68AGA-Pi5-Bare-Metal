/* AGA-PISTORM — video out through the VideoCore HVS (VC6: Pi 4 / CM4).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * The AGA frame is scanned out as one scaled RGBA8888 HVS plane on the same
 * display the P96 VideoCore driver uses. Native (chipset) screen active: I
 * build my own display list in the free display-list RAM above the driver's
 * allocator and point DISPLIST1 at it. RTG screen in front: point DISPLIST1
 * back at whatever list was live before (P96's, or the firmware's). Same
 * mechanism the 68k PI Mailbox GPU driver (vc4gpu.c) proved, moved into
 * Emu68.
 *
 * Display list format: VideoCore.card VC6_SetPanning (scaled plane path).
 */
#include <stdint.h>
#include "aga/chipset.h"
#include "aga_glue.h"

extern void kprintf(const char *fmt, ...);
extern uintptr_t mmu_virt2phys(uintptr_t virt);
extern void arm_flush_cache(uintptr_t addr, uint32_t len);
extern void arm_dcache_invalidate(uintptr_t addr, uint32_t len);

#define LE32(x) __builtin_bswap32(x)            /* Emu68 runs the ARM big-endian */

/* ---- HVS ------------------------------------------------------------------ */
#define ARM_PERIIOBASE      0xF2000000UL
#define HVS_BASE            (ARM_PERIIOBASE + 0x400000)
/* Display-list RAM sits at +0x4000 on the VideoCore VI (Pi 4 / CM4), +0x2000
   on the VideoCore IV (Pi 3), and the plane words differ too. Generation is
   decided once at init (from CNTFRQ, like Emu68) and every builder below
   asks it. Layouts from VideoCore.card's own vc4.c / vc6.c. */
#define DLIST_BASE_VC6      (HVS_BASE + 0x4000)
#define DLIST_BASE_VC4      (HVS_BASE + 0x2000)
static int       hvs_gen = 6;
static uintptr_t dlist_base = DLIST_BASE_VC6;
#define REG_DISPLIST1       (HVS_BASE + 0x24)
#define REG_DISPSTAT1       (HVS_BASE + 0x58)
#define REG_DISPLACT1       (HVS_BASE + 0x34)   /* the list the HVS is scanning NOW (latched from DISPLIST1 at frame start) */

/* Where my two display lists and the scaling kernel sit in the HVS
   display-list RAM. Used to be constants, measured "free" once and then
   hardcoded. They were not free, damn it - the machine reported 331 of 331
   words already in use. VideoCore.card puts its video overlay's CLUT at
   0x400 (overlay.c OVL_CLUT_WORD). An earlier note here blamed the mouse
   pointer too; the driver's source says otherwise - see ptr_probe().

   Now picked when I need them, from a survey of what is actually free with
   the desktop up, and re-picked on every sandbox entry so the answer cannot
   go stale the way the constants did. Values below are only the fallback for
   a machine where no free run is big enough. */
#define LIST_STRIDE         0xA0UL              /* words per list */
#define KERNEL_WORDS        11                  /* one scaling kernel */
/* two lists, then two kernels: KERNEL_WORD scales across, KERNEL_WORD +
   KERNEL_WORDS down - the TV look blends across only */
#define DL_SPAN             (LIST_STRIDE * 2 + 2 * KERNEL_WORDS)
static uint32_t LIST_A      = 0x400UL;
static uint32_t LIST_B      = 0x4A0UL;
static uint32_t KERNEL_WORD = 0x540UL;

#define CTL_VALID           (1UL << 30)
#define CTL_WORDS(n)        (((n) & 0x3f) << 24)
#define CTL_ALPHA_EXPAND    (1UL << 12)
#define CTL_RGB_EXPAND      (1UL << 11)
#define CTL_FORMAT(n)       ((n) & 0x1f)
#define CTL_PIXEL_ORDER(n)  (((n) & 3) << 13)
#define FMT_RGBA8888        7
#define ORDER_ARGB          2                   /* memory bytes B,G,R,A (little-endian 0xAARRGGBB) */
/* The core writes its pixels as native words on a big-endian kernel: memory
   bytes A,R,G,B. Read little-endian by the HVS that is 0xBBGGRRAA, which its
   pixel-order field calls BGRA. Telling the HVS so costs nothing per pixel;
   swapping 230k words a frame on core 3 did. */
#define ORDER_BGRA          1
/* VideoCore IV: no separate alpha word - it rides in POS0 - and the alpha
   mode sits in POS2's top bits. FIXED_NONZERO is what the two lists here
   rely on: opaque where the pixel's alpha byte is set (the core writes
   0xFF), not drawn where the word is zero (the idle plane). */
#define VC4_POS0(x, y)      (((x) & 0xfff) | (((y) & 0xfff) << 12) | (0xffUL << 24))
#define VC4_POS1(w, h)      (((w) & 0xffff) | (((h) & 0xffff) << 16))
#define VC4_POS2(w, h)      (((w) & 0xfff) | (((h) & 0xfff) << 16) | (2UL << 30))
#define VC4_CTL_UNITY       (1UL << 4)
/* The VideoCore IV names its pixel orders the other way round from the VI:
   vc4.c maps Picasso96's A8R8G8B8 - memory bytes A,R,G,B, just the core's
   native words - to HVS_PIXEL_ORDER_RGBA, where the VI wants BGRA for the
   same bytes. Measured 2026-09-14: BGRA on a Pi 3 swaps red and blue
   (Banshee's brown sand came out blue). */
#define ORDER_VC4_ARGB_BYTES 0
#define POS0_X(n)           ((n) & 0x2fff)
#define POS0_Y(n)           (((n) & 0x2fff) << 16)
#define POS1_W(n)           ((n) & 0xffff)
#define POS1_H(n)           (((n) & 0xffff) << 16)
#define POS2_W(n)           ((n) & 0x3fff)
#define POS2_H(n)           (((n) & 0x3fff) << 16)
#define POS2_ALPHA_FIXED    (1UL << 30)
#define POS2_ALPHA(n)       (((n) << 4) & 0xfff0)
#define LIST_END            0x80000000UL
#define PPF_SCALER          0xc0000000UL        /* VideoCore.card default (AGC + bilinear) */
#define PPF_PHASE           128

/* Mitchell-Netravali (B = C = 1/3) kernel, VideoCore.card compute_scaling_kernel layout */
static const uint32_t kernel_words[11] = {
    0x07f40000, 0x07e7f1fa, 0x00600ffd, 0x01fcb035, 0x036988a4, 0x0001c6e3,
    0x036988a4, 0x01fcb035, 0x00600ffd, 0x07e7f1fa, 0x07f40000
};
/* Nearest neighbour for crisp square pixels (agaboot ZOOM ... SHARP): the
   Linux vc4 driver's nearest_neighbour_kernel, (0,0,0,0,0,0,0,0,1,1,1,1,
   255,255,255,255) in the same layout - three 9-bit taps a word, then the
   first five words mirrored. The smooth kernel above softens every pixel
   edge; an Amiga upscaler usually shows hard ones. */
#define KW(a, b, c) (((uint32_t)(a) & 0x1ff) | (((uint32_t)(b) & 0x1ff) << 9) | (((uint32_t)(c) & 0x1ff) << 18))
static const uint32_t kernel_nearest[11] = {
    KW(0, 0, 0), KW(0, 0, 0), KW(0, 0, 1), KW(1, 1, 1), KW(255, 255, 255), KW(255, 255, 0),
    KW(255, 255, 255), KW(1, 1, 1), KW(0, 0, 1), KW(0, 0, 0), KW(0, 0, 0)
};
/* TV: the scaler's four taps all equal - every output pixel is the mean of
   four hires pixels, two lores ones. Games dithered for composite video
   (Virtual Karting: red next to cyan, a colour next to black) put their
   pattern on that exact period, and a PAL TV smeared it into the colour
   meant: grey road, green grass. Averaged over one whole period the pattern
   is gone at every phase; a tent or Gaussian that fits in four taps leaves
   every other column tinted. Across only - rows stay as the vertical kernel
   draws them. */
static const uint32_t kernel_tv[11] = {
    KW(64, 64, 64), KW(64, 64, 64), KW(64, 64, 64), KW(64, 64, 64), KW(64, 64, 64), KW(64, 64, 0),
    KW(64, 64, 64), KW(64, 64, 64), KW(64, 64, 64), KW(64, 64, 64), KW(64, 64, 64)
};
/* The look (agaboot's RTG Image): 0 sharp, 1 smooth, 2 TV. Horizontal and
   vertical kernels are separate words in the list, so TV can blend across
   while the rows keep the smooth kernel. */
static const uint32_t *cur_kernel_h = kernel_words, *cur_kernel_v = kernel_words;

static inline uint32_t reg_rd(uintptr_t a)          { return LE32(*(volatile uint32_t *)a); }
static inline void     reg_wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = LE32(v); }
static inline uint32_t dl_rd(uint32_t w)            { return reg_rd(dlist_base + w * 4); }
static inline void     dl_wr(uint32_t w, uint32_t v) { reg_wr(dlist_base + w * 4, v); }
static void write_kernels(void)
{
    for (int i = 0; i < KERNEL_WORDS; i++) {
        dl_wr(KERNEL_WORD + i, cur_kernel_h[i]);
        dl_wr(KERNEL_WORD + KERNEL_WORDS + i, cur_kernel_v[i]);
    }
}

/* ---- borrowing display-list memory ----------------------------------------
   LIST_A, LIST_B and KERNEL_WORD are addresses in HVS display-list RAM that
   were free when measured. Not mine to keep - other bastards write that RAM
   too (the video overlay's CLUT sits at 0x400). So take a copy before the
   first write, put it back when the screen is let go, wherever the survey
   below placed me.

   First written believing the RTG driver's mouse pointer plane lived in
   these words. VideoCore.card's source (vc6.c VC6_SetPanning) builds the
   pointer plane and its palette inside the driver's own buddy block below
   0x300, image in Amiga fast RAM - and saving/restoring these words did not
   bring the pointer back, which fits. */
#define DL_BORROW_WORDS  DL_SPAN
static uint32_t dl_backup[DL_BORROW_WORDS];
static uint32_t dl_borrow_first;
static int      dl_borrowed;
uint32_t aga_dl_inuse;      /* words that were non-zero when I took them */
uint32_t aga_dl_free_at;    /* start of the longest free run in the dlist RAM */
uint32_t aga_dl_free_len;   /* and how long it is - both published to agastat */

static void dl_survey(void);    /* defined below; called from dl_borrow */

static void dl_borrow(void)
{
    if (dl_borrowed) return;

    /* What is free NOW, desktop up and driver settled - not what somebody
       measured once. */
    dl_survey();
    if (aga_dl_free_len >= DL_SPAN) {
        LIST_A      = aga_dl_free_at;
        LIST_B      = LIST_A + LIST_STRIDE;
        KERNEL_WORD = LIST_B + LIST_STRIDE;
    }

    dl_borrow_first = LIST_A;
    uint32_t used = 0;
    for (uint32_t i = 0; i < DL_BORROW_WORDS; i++) {
        dl_backup[i] = dl_rd(dl_borrow_first + i);
        if (dl_backup[i]) used++;
    }
    aga_dl_inuse = used;        /* 0 = genuinely spare ground */
    dl_borrowed = 1;
    /* Kernels, now the words are mine and their old contents saved: always,
       wherever the lists landed, whichever look is chosen. Used to write
       only when a new place was found - before the backup, so handing back
       "restored" my own kernel - and otherwise boot's kernel stayed:
       agaboot ZOOM ... SHARP picked nearest-neighbour and the screen kept
       the smooth one. */
    write_kernels();
}

/* Where in the display-list RAM is there actually room?

   dlist_words_inuse came back 331 of 331: none of the words at
   LIST_A/LIST_B/KERNEL_WORD were free. They start at overlay.c's
   OVL_CLUT_WORD, the video overlay's palette. That is NOT where the mouse
   pointer lives, so relocating stops a real trespass but is not the pointer
   fix; the PTR_* counters exist to find what is.

   Finds the longest run of zero words in the 4096-word (16 KB) display list
   RAM and reports it, so the next build can put the two lists and the
   scaling kernel where the driver is not - from a measurement, not a guess
   that went stale. */
#define DL_RAM_WORDS  4096

/* Never below 0x500. Per VideoCore.card's own source everything under it is
   spoken for even where it reads zero: buddyalloc.c manages words 0-0x2FF
   (live lists, pointer plane and its palette), vc6.c keeps Picasso96's
   palette and the Unicam list at 0x300, overlay.c puts the video overlay's
   256-entry CLUT at 0x400. A mostly black palette is a long run of zeros;
   the survey must not mistake it for room. */
#define DL_SURVEY_FLOOR 0x500

static void dl_survey(void)
{
    uint32_t best_at = 0, best_len = 0, run_at = 0, run = 0;
    for (uint32_t i = DL_SURVEY_FLOOR; i < DL_RAM_WORDS; i++) {
        if (dl_rd(i) == 0) {
            if (!run) run_at = i;
            run++;
            if (run > best_len) { best_len = run; best_at = run_at; }
        } else {
            run = 0;
        }
    }
    /* dl_return() zeroes my lists before the next survey, so ground used
       last time is free to be picked again. */
    aga_dl_free_at = best_at;
    aga_dl_free_len = best_len;
}

static void dl_return(void)
{
    if (!dl_borrowed) return;
    for (uint32_t i = 0; i < DL_BORROW_WORDS; i++)
        dl_wr(dl_borrow_first + i, dl_backup[i]);
    dl_borrowed = 0;
}

/* ---- the RTG mouse pointer, read out of the driver's live list -------------
   Diagnostic only - nothing here writes. Walks a display list the way
   VideoCore.card vc6.c VC6_SetPanning lays it out, unity and scaled both:
   the screen plane, then the pointer plane (CTL, POS0 at +1, PTR0 at +6, 18
   words), then an optional video overlay plane, then 0x80000000, one zero
   word (colour 0, transparent) and the pointer's three colours. Fills six
   counters from `base`: LIST PLANES CTL POS0 IMAGE PAL. */
static void ptr_probe(uint32_t list, int base)
{
    if (hvs_gen != 6) return;            /* VC6 layout only; diagnostic */
    uint32_t planes = 0, ctl2 = 0, pos0 = 0, image = 0, pal = 0;
    uint32_t o = list;
    for (int n = 0; n < 8 && o + 6 < DL_RAM_WORDS; n++) {
        uint32_t ctl = dl_rd(o);
        if (ctl == LIST_END) {
            pal = dl_rd(o + 2);             /* terminator, colour 0, colour 1 */
            break;
        }
        uint32_t words = (ctl >> 24) & 0x3f;
        if (!(ctl & CTL_VALID) || words == 0) break;
        if (++planes == 2) {                /* plane 2 is the pointer */
            ctl2  = ctl;
            pos0  = dl_rd(o + 1);
            image = dl_rd(o + 6);
        }
        o += words;
    }
    aga_diag_set(base + 0, list);
    aga_diag_set(base + 1, planes);
    aga_diag_set(base + 2, ctl2);
    aga_diag_set(base + 3, pos0);
    aga_diag_set(base + 4, image);
    aga_diag_set(base + 5, pal);
}

/* ---- mailbox (only used at init, on core 0) ------------------------------- */
#define MBOX_BASE           (ARM_PERIIOBASE + 0xB880)
#define MBOX_READ           (*(volatile uint32_t *)(MBOX_BASE + 0x00))
#define MBOX_STATUS         (*(volatile uint32_t *)(MBOX_BASE + 0x18))
#define MBOX_WRITE          (*(volatile uint32_t *)(MBOX_BASE + 0x20))
#define MBOX_FULL           0x80000000u
#define MBOX_EMPTY          0x40000000u
/* 128 bytes on a 64-byte boundary: two whole cache lines nothing else lives
   in. Was aligned(16), so the lines could be shared with neighbouring
   statics, and a neighbour written by another core between the clean and the
   firmware's answer dirties the line again with the OLD request in it -
   written back on eviction, over the answer. Cost me a damn afternoon, that. */
static uint32_t req[32] __attribute__((aligned(64)));

static inline uint64_t mbox_now(void) { uint64_t t; __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(t)); return t; }

/* One property-channel call. Waits for MY answer: the firmware hands back
   the buffer address it was given, and a reply for some other caller's
   buffer (left in the queue, or arriving first) is not mine to stop at. My
   first version broke on any channel-8 reply and then read a buffer the
   firmware had not answered yet: the temperature read at every sandbox
   entry/leave came back with response code 0 on both boards all along,
   while the call at video init happened to work. Bounded at 100 ms so a
   firmware that never answers cannot hang the caller. */
static int mbox_call(void)
{
    uintptr_t phys = mmu_virt2phys((uintptr_t)req);
    uint32_t addr = (uint32_t)(phys & ~0xFu);
    uint64_t f; __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
    uint64_t end = mbox_now() + f / 10;
    arm_flush_cache((uintptr_t)req, sizeof req);
    while (LE32(MBOX_STATUS) & MBOX_FULL) if (mbox_now() > end) { aga_diag_inc(AGA_D_MBOX_TIMEOUTS); return -1; }
    MBOX_WRITE = LE32(addr | 8);
    for (;;) {
        while (LE32(MBOX_STATUS) & MBOX_EMPTY)
            if (mbox_now() > end) { aga_diag_inc(AGA_D_MBOX_TIMEOUTS); return -1; }
        uint32_t r = LE32(MBOX_READ);
        if ((r & 0xF) == 8 && (r & ~0xFu) == addr) break;
        aga_diag_inc(AGA_D_MBOX_FOREIGN);
    }
    arm_dcache_invalidate((uintptr_t)req, sizeof req);
    return (LE32(req[1]) == 0x80000000u) ? 0 : -1;
}

/* The firmware's view of the SoC: temperature (millidegrees) and the
   GET_THROTTLED bits - 0 under-voltage now, 1 frequency capped now, 2
   throttled now, 3 soft temp limit now; bits 16-19 the same since boot.
   Independent of the video path, works on a Pi 3 too. */
int aga_soc_status(uint32_t *temp_mc, uint32_t *throttled)
{
    int c = 1;
    req[c++] = 0;
    req[c++] = LE32(0x30006); req[c++] = LE32(8); req[c++] = 0;   /* GET_TEMPERATURE id 0 */
    int tpos = c; req[c++] = 0; req[c++] = 0;
    req[c++] = LE32(0x30046); req[c++] = LE32(4); req[c++] = 0;   /* GET_THROTTLED, 0 = do not clear */
    int fpos = c; req[c++] = 0;
    req[c++] = 0;
    req[0] = LE32(c << 2);
    mbox_call();
    aga_diag_inc(AGA_D_SOC_CALLS);
    aga_diag_set(AGA_D_SOC_CODE, LE32(req[1]));   /* $80000000 = the firmware answered */
    if (LE32(req[1]) != 0x80000000u) return -1;
    *temp_mc = LE32(req[tpos + 1]);
    *throttled = LE32(req[fpos]);
    return 0;
}

/* The firmware's own display blanking (property tag 0x40003), the call
   VideoCore.card makes for Picasso96's SetSwitch. A Pi 4's firmware seems to
   ignore it; a Pi 3's honours it, and if the unblank never comes the desktop
   is drawn into a dark output. Sent on the way out on a VideoCore IV. */
static int fw_blank(int blank)
{
    int c = 1;
    req[c++] = 0;
    req[c++] = LE32(0x40003); req[c++] = LE32(4); req[c++] = 0;
    int vpos = c; req[c++] = LE32((uint32_t)(blank ? 1 : 0));
    req[c++] = 0;
    req[0] = LE32(c << 2);
    mbox_call();
    return (LE32(req[1]) == 0x80000000u) ? (int)(LE32(req[vpos]) & 1) : -1;
}

/* ---- state ---------------------------------------------------------------- */
static uint8_t  *fb_va;             /* two frames of AGA_OUT_W x AGA_OUT_H x 4, uncached */
static uintptr_t fb_phys;
static int       fb_page;
static uint32_t  disp_w, disp_h;
static uint32_t  dst_w, dst_h, dst_x, dst_y;
static uint32_t  scale_x, scale_y;  /* 16.16, src/dst */
/* The part of the frame shown full screen (agaboot ZOOM). The frame is the
   whole overscan area, 800 x 286 from lores column $50 line $1A, and a
   standard 640 x 256 screen is only the middle of it: fitted whole, a
   Workbench came out at 63% of a 1080p screen's width with a wide border all
   round, where an Amiga upscaler shows the visible area. The plane just
   starts further in: same pitch, smaller source, nothing more to render. */
static uint32_t  crop_x, crop_y, crop_w = AGA_OUT_W, crop_h = AGA_OUT_H, crop_off;
static int       zoom_gen, cur_zoom_gen = -1;
static void fit(void);
static uint32_t  saved_list;        /* DISPLIST1 as found before I took over */

/* A map of display-list RAM into the diagnostic log: every run of non-zero
   words as start:length (hex words), plus DISPLIST1. On the Pi 3 the survey
   found no free run at all (2026-09-14) and the lists fell back onto the
   compile-time words; this says what the RAM really holds - at boot, first
   frame and after the hand-back - with no serial console. */
static void hex_put(char *d, uint32_t v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) { d[i] = "0123456789abcdef"[v & 15]; v >>= 4; }
}
static void dl_map_log(const char *tag)
{
    char line[120];
    int n = 0;
    while (*tag && n < 24) line[n++] = *tag++;
    line[n++] = ' '; line[n++] = 'L';
    hex_put(line + n, reg_rd(REG_DISPLIST1), 4); n += 4; line[n++] = ' ';
    uint32_t run_at = 0, run = 0; int runs = 0;
    for (uint32_t i = 0; i <= DL_RAM_WORDS && runs < 12; i++) {
        uint32_t v = (i < DL_RAM_WORDS) ? dl_rd(i) : 0;
        if (v) { if (!run) run_at = i; run++; }
        else if (run) {
            if (n + 9 >= (int)sizeof line) break;
            hex_put(line + n, run_at, 3); n += 3; line[n++] = ':';
            hex_put(line + n, run, 3); n += 3; line[n++] = ' ';
            run = 0; runs++;
        }
    }
    line[n] = 0;
    aga_diag_log(line);
}
/* eight words of a list, for the same log */
static void dl_words_log(const char *tag, uint32_t at)
{
    char line[120];
    int n = 0;
    while (*tag && n < 24) line[n++] = *tag++;
    line[n++] = ' '; hex_put(line + n, at, 4); n += 4; line[n++] = ':';
    for (int i = 0; i < 8; i++) { line[n++] = ' '; hex_put(line + n, dl_rd(at + i), 8); n += 8; }
    line[n] = 0;
    aga_diag_log(line);
}

/* The watch. hide() arms it; the housekeeper core calls aga_hvs_service()
   every loop, one sample per 20 ms for three seconds: does DISPLIST1 still
   hold what I wrote, what does DISPLACT1 say the HVS is really scanning,
   does the line counter move at all between samples. Last sample dumps the
   map and the live list's first words. */
static volatile uint64_t watch_next, watch_end;
static uint32_t watch_list_prev, watch_stat_prev;
static int      watch_samples;
static inline uint64_t cnt_now(void) { uint64_t t; __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(t)); return t; }
static void watch_arm(void)
{
    uint64_t f; __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
    uint64_t now = cnt_now();
    watch_samples = 0;
    watch_list_prev = reg_rd(REG_DISPLIST1);
    watch_stat_prev = reg_rd(REG_DISPSTAT1);
    aga_diag_set(AGA_D_WATCH_SAMPLES, 0);
    aga_diag_set(AGA_D_WATCH_LIST_CHANGES, 0);
    aga_diag_set(AGA_D_WATCH_STAT_MOVES, 0);
    aga_diag_set(AGA_D_WATCH_LACT_FIRST, reg_rd(REG_DISPLACT1));
    watch_end = now + f * 3;
    __atomic_store_n(&watch_next, now + f / 50, __ATOMIC_RELEASE);
}
/* Wait until the HVS latched DISPLIST1 into DISPLACT1 - it does that at a
   frame start only - so the words of the list being scanned can be
   rewritten. Bounded: a stalled channel must not stall me too. Returns 1
   when DISPLACT1 reads the list asked for. */
static int wait_latched(uint32_t list, uint32_t timeout_us)
{
    uint64_t f; __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
    uint64_t end = cnt_now() + (f * timeout_us) / 1000000u;
    do {
        if (reg_rd(REG_DISPLACT1) == list) return 1;
    } while (cnt_now() < end);
    return reg_rd(REG_DISPLACT1) == list;
}
void aga_hvs_service(void)
{
    if (!(AGA_PI3_BUILD && AGA_PROBES_ON)) return;   /* Pi 3 test kernels only */
    uint64_t nx = __atomic_load_n(&watch_next, __ATOMIC_ACQUIRE);
    if (!nx) return;
    uint64_t now = cnt_now();
    if (now < nx) return;
    uint64_t f; __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
    uint32_t list = reg_rd(REG_DISPLIST1);
    uint32_t lact = reg_rd(REG_DISPLACT1);
    uint32_t stat = reg_rd(REG_DISPSTAT1);
    if (list != watch_list_prev) aga_diag_inc(AGA_D_WATCH_LIST_CHANGES);
    if ((stat & 0xfff) != (watch_stat_prev & 0xfff)) aga_diag_inc(AGA_D_WATCH_STAT_MOVES);
    watch_list_prev = list; watch_stat_prev = stat;
    watch_samples++;
    aga_diag_set(AGA_D_WATCH_SAMPLES, (uint32_t)watch_samples);
    aga_diag_set(AGA_D_WATCH_LIST_LAST, list);
    aga_diag_set(AGA_D_WATCH_LACT_LAST, lact);
    aga_diag_set(AGA_D_WATCH_STAT_LAST, stat);
    aga_diag_set(AGA_D_WATCH_CTL_LAST, dl_rd(lact));
    aga_diag_set(AGA_D_WATCH_PTR0_LAST, dl_rd(lact + 4));
    if (now >= watch_end) {
        __atomic_store_n(&watch_next, (uint64_t)0, __ATOMIC_RELEASE);
        dl_map_log("[AGA] dlist@+3s");
        dl_words_log("[AGA] DISPLACT1 words", lact);
        if (list != lact) dl_words_log("[AGA] DISPLIST1 words", list);
    } else {
        __atomic_store_n(&watch_next, now + f / 50, __ATOMIC_RELEASE);
    }
}
static uint32_t  cur_list;          /* LIST_A/LIST_B when mine is live, else 0 */
static uint32_t  ptr0_word;         /* dlist word index of my plane's PTR0 */
static int       video_ok;

#define FB_BYTES   (AGA_OUT_W * AGA_OUT_H * 4)

int aga_video_init_at(uint8_t *fbmem_va, uintptr_t fbmem_phys)
{
    fb_va = fbmem_va;
    fb_phys = fbmem_phys;

    /* Which HVS this is. Emu68 tells a Pi 3 from a Pi 4 by the generic timer
       frequency - 19.2 MHz vs 54 MHz - and I do the same. A VC6 list written
       into a VC4 scaler corrupts it (the first Pi 3 boot of this kernel froze
       dead on the Emu68 logo that way), so the generation decides the RAM
       offset and every plane word from here on. */
    {
        uint64_t cntfrq;
        __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(cntfrq));
        if (cntfrq <= 20000000) { hvs_gen = 4; dlist_base = DLIST_BASE_VC4; }
        else                    { hvs_gen = 6; dlist_base = DLIST_BASE_VC6; }
        kprintf("[AGA] HVS: VideoCore %s, display lists at %p\n", hvs_gen == 4 ? "IV (Pi 3)" : "VI (Pi 4)", (void *)dlist_base);
    }
    if (hvs_gen == 4 && !AGA_PI3_BUILD) {
        /* Pi 4 kernel on a Pi 3. Its lists are VC6 lists which corrupt a
           VC4 scaler, so no AGA picture: games run, the AGA toggle tells
           the user to rerun the installer for the Pi 3 kernel. */
        aga_diag_log("[AGA] HVS: Pi 4 kernel on a Pi 3 - no AGA picture, reinstall for the Pi 3");
        return -1;
    }
    if (AGA_PI3_BUILD && AGA_PROBES_ON) dl_map_log("[AGA] dlist@boot");

    /* physical display size */
    int c = 1;
    req[c++] = 0;
    req[c++] = LE32(0x40003); req[c++] = LE32(8); req[c++] = 0;
    int pos = c;
    req[c++] = 0; req[c++] = 0;
    req[c++] = 0;
    req[0] = LE32(c << 2);
    mbox_call();
    disp_w = LE32(req[pos]);
    disp_h = LE32(req[pos + 1]);
    if (disp_w < 320 || disp_h < 200 || disp_w > 4096 || disp_h > 4096) {
        kprintf("[AGA] HVS: implausible display size %dx%d, video disabled\n", disp_w, disp_h);
        return -1;
    }

    fit();

    write_kernels();

    saved_list = reg_rd(REG_DISPLIST1);
    cur_list = 0;
    video_ok = 1;
    kprintf("[AGA] HVS: display %dx%d, AGA plane %dx%d at %d,%d (scale %08x/%08x), fb %p\n",
            disp_w, disp_h, dst_w, dst_h, dst_x, dst_y, scale_x, scale_y, (void *)fb_phys);
    return 0;
}

int aga_video_init(void)
{
    return video_ok ? 0 : -1;
}

/* The frame about to be shown, from the chipset loop
   (aga_video_set_frame): interlaced and woven by the core - both pages as
   one frame of 572 rows, its own field on rows 2y + frame_row
   (aga_set_weave) - and PAL or NTSC. What the plane reads follows from it
   (set_source): src_rows rows of src_pitch bytes from crop_off on. */
static int frame_woven, frame_row, frame_ntsc;
static uint32_t src_rows = AGA_OUT_H, src_pitch = AGA_OUT_W * 4;

/* Fit the shown part of the frame into the display. Scale (agaboot RTG
   Image, $597S), RGB2RTG's three:
     0 4:3      the shape a real monitor gives - a hires pixel is 0.52 of a
                line's height (14.75 MHz square-pixel rate over the 28.37
                MHz hires one, a line two PAL scanlines tall: RGB2RTG's
                measure) - as large as fits
     1 integer  that shape, whole number of display lines per Amiga line:
                sharpest, scanlines come out even
     2 fill     the whole display, shape or not
   Up to 1.106 the one fit took hires pixels as square on doubled lines, 4%
   narrower than a monitor.

   An NTSC hires pixel is 0.43 of a line's height (12.27 MHz square over the
   same 28.37 MHz), RGB2RTG's measure too. The TV border ($59Bn across,
   $59Cn down, 0-10%, RGB2RTG's) keeps that much of the display clear round
   the picture, for a TV that cuts the edges off 1080p: the picture fits into
   what is left, in its shape, centred. */
static int scale_mode;
static int border_x, border_y;
static void set_source(void);
static void fit(void)
{
    uint32_t aw = disp_w - disp_w * (uint32_t)border_x / 100, ah = disp_h - disp_h * (uint32_t)border_y / 100;
    if (scale_mode == 2) {
        dst_w = aw;
        dst_h = ah;
    } else {
        uint64_t sw = (uint64_t)crop_w * (frame_ntsc ? 430 : 520), sh = (uint64_t)crop_h * 1000;   /* the shape */
        if ((uint64_t)aw * sh <= (uint64_t)ah * sw) { dst_w = aw; dst_h = (uint32_t)(aw * sh / sw); }
        else                                        { dst_h = ah; dst_w = (uint32_t)(ah * sw / sh); }
        if (scale_mode == 1 && dst_h >= crop_h) {
            dst_h = (dst_h / crop_h) * crop_h;
            dst_w = (uint32_t)(dst_h * sw / sh);
        }
    }
    if (dst_w > aw) dst_w = aw;
    if (dst_h > ah) dst_h = ah;
    if (!dst_w) dst_w = 1;
    if (!dst_h) dst_h = 1;
    dst_x = (disp_w - dst_w) / 2;
    dst_y = (disp_h - dst_h) / 2;
    scale_x = (0x10000u * crop_w) / dst_w;
    set_source();                       /* the rows read, and so the vertical step */
}

/* 0: the whole 800 x 286 overscan frame, 1: 720 x 272 (what a TV shows),
   2: 640 x 256 (the standard screen, DIWSTRT $2C81: column 114, line 18 of
   the frame). Takes effect on the next frame. Column 114 is measured: six
   games' snapshots put DIW H n at column 2 x (n - 72). Up to 1.106 this said
   98, eight lores pixels early - a standard screen lost its right edge and
   showed as much border on the left - and 720 x 272 sat to match.

   Picture position moves it on top of the crop, RGB2RTG's way: right by
   pos_x hires pixels means the crop window starts pos_x further LEFT in the
   frame. The window never leaves the frame, so a position one size allows
   the next may clamp - FULL has nowhere to go at all. Steps of two hires
   pixels (one lores pixel), keeping the plane pointer on eight bytes; 1.103
   held it on sixteen and so started 640 x 256 a lores pixel early, at 96. */
static const uint16_t zoom_rect[3][4] = { { 0, 0, 800, 286 }, { 74, 10, 720, 272 }, { 114, 18, 640, 256 } };
/* NTSC's frame ends at line 262, row 236 - rows below stay black - so it has
   237 rows, and its standard screen is 640 x 200 in the same place: RGB2RTG
   frames an NTSC picture the same way. */
static const uint16_t zoom_rect_ntsc[3][4] = { { 0, 0, 800, 237 }, { 74, 10, 720, 227 }, { 114, 18, 640, 200 } };
static int zoom_mode, pos_x, pos_y;
static void apply_crop(void)
{
    const uint16_t *z = (frame_ntsc ? zoom_rect_ntsc : zoom_rect)[zoom_mode];
    int rows = frame_ntsc ? 237 : AGA_OUT_H;
    int cx = (int)z[0] - pos_x, cy = (int)z[1] - pos_y;
    if (cx > AGA_OUT_W - (int)z[2]) cx = AGA_OUT_W - (int)z[2];
    if (cx < 0) cx = 0;
    if (cy > rows - (int)z[3]) cy = rows - (int)z[3];
    if (cy < 0) cy = 0;
    crop_x = (uint32_t)cx & ~1u; crop_y = (uint32_t)cy; crop_w = z[2]; crop_h = z[3];
    if (disp_w) fit();
    else set_source();
    zoom_gen++;
}

/* The rows the plane reads. A woven frame is shown whole - both fields, twice
   the rows, a display row or more each - when the picture is tall enough on
   the display. Shrinking would need line buffer memory this plane does not
   have (build_list: "the only plane"), so a smaller picture shows only the
   frame's own field, every other row of the woven one, as it looked before
   the flicker fixer. */
static int shown_weave;
static void set_source(void)
{
    shown_weave = frame_woven && dst_h >= 2 * crop_h;
    int field = frame_woven && !shown_weave;
    src_rows = shown_weave ? 2 * crop_h : crop_h;
    src_pitch = AGA_OUT_W * 4 * (field ? 2 : 1);
    uint32_t row0 = shown_weave ? 2 * crop_y : field ? 2 * crop_y + (uint32_t)frame_row : crop_y;
    crop_off = (row0 * AGA_OUT_W + crop_x) * 4;
    scale_y = (0x10000u * src_rows) / (dst_h ? dst_h : 1);
}

/* Once per frame from the chipset loop (core 3), before aga_video_present:
   what the core made of the frame it just finished. Either kind of change is
   a new geometry; a field shown alone moves every frame, only the plane
   pointer has to follow. */
void aga_video_set_frame(int woven, int row, int ntsc)
{
    int changed = (woven != frame_woven) || (ntsc != frame_ntsc);
    frame_woven = woven;
    frame_row = row;
    frame_ntsc = ntsc;
    if (changed) apply_crop();
    else if (woven) set_source();
}
static void calib_refresh(void);   /* the Position screen, below */

void aga_video_set_zoom(int mode)
{
    if (mode < 0 || mode > 2) mode = 0;
    zoom_mode = mode;
    apply_crop();
}

/* $57nn / $56nn: right / down, in hires pixels / lines, signed */
void aga_video_set_pos_x(int x) { pos_x = x; apply_crop(); calib_refresh(); }
void aga_video_set_pos_y(int y) { pos_y = y; apply_crop(); calib_refresh(); }

/* Sharp (nearest neighbour), smooth, or TV. The HVS reads the kernels every
   line, so writing them takes effect at once - at worst one frame mixes the
   two. */
void aga_video_set_look(int look)
{
    if (look < 0 || look > 2) look = 1;
    cur_kernel_v = look == 0 ? kernel_nearest : kernel_words;
    cur_kernel_h = look == 0 ? kernel_nearest : look == 2 ? kernel_tv : kernel_words;
    /* only while the words are mine: on the desktop they belong to the RTG
       driver; dl_borrow writes the chosen kernels when a game takes over */
    if (video_ok && dl_borrowed) write_kernels();
}
void aga_video_set_sharp(int on) { aga_video_set_look(on ? 0 : 1); }

/* $597S: scale, 0 4:3 / 1 integer / 2 fill (fit, above) */
void aga_video_set_scale(int mode)
{
    scale_mode = (mode >= 0 && mode <= 2) ? mode : 0;
    if (disp_w) fit();
    zoom_gen++;
    calib_refresh();
}

/* $59Bn / $59Cn: the TV border across / down, 0-10% (fit, above) */
void aga_video_set_border(int down, int pct)
{
    pct = pct < 0 ? 0 : pct > 10 ? 10 : pct;
    if (down) border_y = pct; else border_x = pct;
    if (disp_w) fit();
    zoom_gen++;
    calib_refresh();
}

/* Scanlines ($598L, agaboot RTG Image), RGB2RTG's: a second plane over the
   picture, one row per display line, black where an Amiga line ends and clear
   elsewhere, SCAN_W pixels wide and stretched across by the scaler. The HVS
   blends it as it scans out; nothing per frame. Levels as a Framethrower's:
   off, 25, 50, 75, 100% dark. Only where every Amiga line gets two display
   rows or more; even with Scale integer, and with 4:3 or fill some come out
   a row thicker than others. The image sits in the frame reserve behind the
   two pages - uncached, as the HVS reads it. */
#define SCAN_OFF   0x200000u
#define SCAN_W     16
_Static_assert(2 * FB_BYTES <= SCAN_OFF, "the scanline image would overlap the pages");
#define CTL_SCL(s) ((((uint32_t)(s)) << 5) | (((uint32_t)(s)) << 8))   /* both planes' scaling mode */
#define SCL_H_PPF_V_NONE 4
static const uint8_t scan_alpha[5] = { 0, 64, 128, 192, 255 };
static int scan_level, lscan_level;
static uint32_t mask_rows, mask_src, mask_level;   /* what the image in memory was written for */

void aga_video_set_scanlines(int level)
{
    scan_level = (level >= 0 && level <= 4) ? level : 0;
    zoom_gen++;
    calib_refresh();
}

/* $59En: scanlines for an interlaced screen shown woven, RGB2RTG's
   "Interlaced": its rows are lines of their own, so a dark row goes after
   each when the display is tall enough - off (0) suits most */
void aga_video_set_laced_scanlines(int level)
{
    lscan_level = (level >= 0 && level <= 4) ? level : 0;
    zoom_gen++;
}

/* The image for this geometry, written when it is not already; 0 = none now.
   Lines are the rows the plane reads: one per Amiga line, or per woven row
   for an interlaced screen. */
static int scan_ready(void)
{
    int level = frame_woven ? lscan_level : scan_level;
    uint32_t lines = src_rows;
    if (!level || dst_h < 2 * lines) return 0;
    if ((uint64_t)SCAN_OFF + (uint64_t)dst_h * SCAN_W * 4 > AGA_FB_RESERVE) return 0;
    if (mask_rows == dst_h && mask_src == lines && mask_level == (uint32_t)level) return 1;
    uint32_t *m = (uint32_t *)(fb_va + SCAN_OFF);
    uint32_t a = (uint32_t)scan_alpha[level] << 24;        /* black; bytes A,R,G,B like the frames */
    for (uint32_t r = 0; r < dst_h; r++) {
        uint32_t line = ((2 * r + 1) * lines) / (2 * dst_h);
        uint32_t next = ((2 * r + 3) * lines) / (2 * dst_h);
        uint32_t v = (next != line || r + 1 == dst_h) ? a : 0;   /* a line's last row */
        for (int x = 0; x < SCAN_W; x++) *m++ = v;
    }
    mask_rows = dst_h; mask_src = lines; mask_level = (uint32_t)level;
    return 1;
}

/* The scanline plane at word o, over the picture, scaled across only (no
   line buffer needed). Returns the word after it. */
static uint32_t scan_plane(uint32_t o)
{
    uint32_t start = o++;                        /* its control word last, like the picture's */
    if (hvs_gen == 4) {
        dl_wr(o++, VC4_POS0(dst_x, dst_y));
        dl_wr(o++, VC4_POS1(dst_w, dst_h));
        dl_wr(o++, (SCAN_W & 0xfff) | ((dst_h & 0xfff) << 16));        /* POS2: source size, alpha per pixel */
    } else {
        dl_wr(o++, POS0_X(dst_x) | POS0_Y(dst_y));
        dl_wr(o++, POS2_ALPHA(0xfff));                                   /* alpha per pixel */
        dl_wr(o++, POS1_H(dst_h) | POS1_W(dst_w));
        dl_wr(o++, POS2_H(dst_h) | POS2_W(SCAN_W));
    }
    dl_wr(o++, 0xdeadbeefUL);                                            /* POS3 ctx (HVS) */
    dl_wr(o++, 0xc0000000UL | (uint32_t)(fb_phys + SCAN_OFF));
    dl_wr(o++, 0xdeadbeefUL);                                            /* PTRCTX0 (HVS) */
    dl_wr(o++, SCAN_W * 4);                                              /* pitch */
    dl_wr(o++, ((((uint32_t)SCAN_W << 16) / dst_w) << 8) | PPF_SCALER | PPF_PHASE);   /* across */
    for (int i = 0; i < 4; i++) dl_wr(o++, KERNEL_WORD);                /* any: the rows are flat */
    dl_wr(start, CTL_VALID | CTL_WORDS(o - start) | CTL_ALPHA_EXPAND | CTL_RGB_EXPAND
                 | CTL_FORMAT(FMT_RGBA8888) | CTL_PIXEL_ORDER(hvs_gen == 4 ? ORDER_VC4_ARGB_BYTES : ORDER_BGRA)
                 | CTL_SCL(SCL_H_PPF_V_NONE));
    return o;
}

/* Build my display list in the block that is not live: one scaled plane,
   plus the scanlines' over it when on. */
static void build_list(uint32_t block, uintptr_t frame_phys)
{
    uint32_t o = block + 1;
    if (hvs_gen == 4) {
        dl_wr(o++, VC4_POS0(dst_x, dst_y));                           /* POS0: x, y, alpha */
        dl_wr(o++, VC4_POS1(dst_w, dst_h));                           /* scaled destination size */
        dl_wr(o++, VC4_POS2(crop_w, src_rows));                       /* source size, alpha mode */
    } else {
        dl_wr(o++, POS0_X(dst_x) | POS0_Y(dst_y));                       /* POS0 */
        dl_wr(o++, POS2_ALPHA_FIXED | POS2_ALPHA(0xfff));                /* POS1 (alpha, VC6) */
        dl_wr(o++, POS1_H(dst_h) | POS1_W(dst_w));                       /* scaled destination size */
        dl_wr(o++, POS2_H(src_rows) | POS2_W(crop_w));                   /* source size */
    }
    dl_wr(o++, 0xdeadbeefUL);                                        /* POS3 ctx (HVS) */
    ptr0_word = o;
    dl_wr(o++, 0xc0000000UL | (uint32_t)(frame_phys + crop_off));    /* PTR0: the shown part */
    dl_wr(o++, 0xdeadbeefUL);                                        /* PTRCTX0 (HVS) */
    dl_wr(o++, src_pitch);                                           /* pitch: a field alone skips rows */
    dl_wr(o++, 0);                                                   /* LBM base: the only plane */
    dl_wr(o++, (scale_x << 8) | PPF_SCALER | PPF_PHASE);             /* PPF0 horizontal */
    dl_wr(o++, (scale_y << 8) | PPF_SCALER | PPF_PHASE);             /* PPF1 vertical */
    dl_wr(o++, 0);                                                   /* scratch (HVS) */
    dl_wr(o++, KERNEL_WORD);                        /* kernels: HPPF plane 0 (across) */
    dl_wr(o++, KERNEL_WORD + KERNEL_WORDS);         /* VPPF plane 0 (down) */
    dl_wr(o++, KERNEL_WORD);                        /* plane 1's, unused by RGB */
    dl_wr(o++, KERNEL_WORD + KERNEL_WORDS);
    dl_wr(block, CTL_VALID | CTL_WORDS(o - block) | CTL_ALPHA_EXPAND | CTL_RGB_EXPAND
               | CTL_FORMAT(FMT_RGBA8888) | CTL_PIXEL_ORDER(hvs_gen == 4 ? ORDER_VC4_ARGB_BYTES : ORDER_BGRA));
    if (scan_ready()) o = scan_plane(o);
    dl_wr(o++, LIST_END);
}

/* Length of a plane list in words (0 if it does not look like one). */
static uint32_t list_len(uint32_t start)
{
    uint32_t n = 0;
    for (;;) {
        uint32_t ctl = dl_rd(start + n);
        if (ctl == LIST_END) return n;
        if (!(ctl & CTL_VALID)) return 0;
        uint32_t words = (ctl >> 24) & 0x3f;
        if (words == 0 || n + words > 0x70) return 0;
        n += words;
    }
}

/* Geometry of the first plane of a list (the RTG screen): where the screen's
   pixel (0,0) lands on the display and its scale (16.16 display px per screen px). */
static void base_plane_geometry(uint32_t start, int *ox, int *oy, uint32_t *sx, uint32_t *sy, uint32_t *modew)
{
    uint32_t ctl = dl_rd(start);
    uint32_t pos0 = dl_rd(start + 1);
    *sx = *sy = 0x10000; *modew = disp_w;
    if (hvs_gen == 4) {
        /* VC4: POS0 = x | y<<12 | alpha; unity lists go POS0, POS2, scaled ones
           POS0, POS1(dst), POS2(src), and the unity flag is bit 4 */
        *ox = pos0 & 0xfff; *oy = (pos0 >> 12) & 0xfff;
        if (ctl & VC4_CTL_UNITY) {
            *modew = dl_rd(start + 2) & 0xfff;
        } else {
            uint32_t dst = dl_rd(start + 2), src = dl_rd(start + 3);
            uint32_t dw = dst & 0xffff, dh = (dst >> 16) & 0xffff;
            uint32_t sw = src & 0xfff, sh = (src >> 16) & 0xfff;
            if (sw && sh && dw && dh) { *sx = (dw << 16) / sw; *sy = (dh << 16) / sh; *modew = sw; }
        }
        return;
    }
    *ox = pos0 & 0x2fff; *oy = (pos0 >> 16) & 0x2fff;
    if (ctl & (1UL << 15)) {                         /* UNITY: POS0, POS1(alpha), POS2(size) */
        uint32_t pos2 = dl_rd(start + 3);
        *modew = pos2 & 0x3fff;
    } else {                                         /* scaled: POS0, POS1(alpha), POS1(dst), POS2(src) */
        uint32_t dst = dl_rd(start + 3), src = dl_rd(start + 4);
        uint32_t dw = dst & 0xffff, dh = (dst >> 16) & 0xffff;
        uint32_t sw = src & 0x3fff, sh = (src >> 16) & 0x3fff;
        if (sw && sh && dw && dh) { *sx = (dw << 16) / sw; *sy = (dh << 16) / sh; *modew = sw; }
    }
}

/* Windowed: the whole frame in the window - of a woven frame its own field */
static uint32_t win_off(void) { return frame_woven ? (uint32_t)frame_row * AGA_OUT_W * 4 : 0; }

/* Windowed: copy the live RTG list, insert my plane after its first plane (so
   the mouse pointer stays on top), scaled into the window rectangle. */
static void build_windowed_list(uint32_t block, uint32_t base, uintptr_t frame_phys, int wx, int wy, int ww, int wh)
{
    uint32_t n = list_len(base);
    int ox, oy; uint32_t sx, sy, modew;
    base_plane_geometry(base, &ox, &oy, &sx, &sy, &modew);
    uint32_t first = (dl_rd(base) >> 24) & 0x3f;
    /* window rectangle in display pixels */
    int dx = ox + (int)(((int64_t)wx * sx) >> 16);
    int dy = oy + (int)(((int64_t)wy * sy) >> 16);
    int dw = (int)(((int64_t)ww * sx) >> 16);
    int dh = (int)(((int64_t)wh * sy) >> 16);
    if (dw < 16) dw = 16;
    if (dh < 16) dh = 16;
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    if (dx + dw > (int)disp_w) dw = (int)disp_w - dx;
    if (dy + dh > (int)disp_h) dh = (int)disp_h - dy;
    if (dw < 16 || dh < 16) { build_list(block, frame_phys); return; }
    uint32_t scx = (0x10000u * AGA_OUT_W) / (uint32_t)dw;
    uint32_t scy = (0x10000u * AGA_OUT_H) / (uint32_t)dh;

    uint32_t o = block;
    for (uint32_t i = 0; i < first; i++) dl_wr(o++, dl_rd(base + i));      /* RTG screen plane */
    uint32_t plane = o++;
    if (hvs_gen == 4) {
        dl_wr(o++, VC4_POS0(dx, dy));
        dl_wr(o++, VC4_POS1(dw, dh));
        dl_wr(o++, VC4_POS2(AGA_OUT_W, AGA_OUT_H));
    } else {
        dl_wr(o++, POS0_X(dx) | POS0_Y(dy));
        dl_wr(o++, POS2_ALPHA_FIXED | POS2_ALPHA(0xfff));
        dl_wr(o++, POS1_H(dh) | POS1_W(dw));
        dl_wr(o++, POS2_H(AGA_OUT_H) | POS2_W(AGA_OUT_W));
    }
    dl_wr(o++, 0xdeadbeefUL);
    ptr0_word = o;
    /* a woven frame: its own field, every other row (win_off, present) */
    dl_wr(o++, 0xc0000000UL | (uint32_t)(frame_phys + win_off()));
    dl_wr(o++, 0xdeadbeefUL);
    dl_wr(o++, AGA_OUT_W * 4 * (frame_woven ? 2 : 1));
    dl_wr(o++, 8 * modew + 1024);                       /* LBM: after the RTG plane and its mouse pointer */
    dl_wr(o++, (scx << 8) | PPF_SCALER | PPF_PHASE);
    dl_wr(o++, (scy << 8) | PPF_SCALER | PPF_PHASE);
    dl_wr(o++, 0);
    dl_wr(o++, KERNEL_WORD); dl_wr(o++, KERNEL_WORD + KERNEL_WORDS);    /* across, down (as build_list) */
    dl_wr(o++, KERNEL_WORD); dl_wr(o++, KERNEL_WORD + KERNEL_WORDS);
    dl_wr(plane, CTL_VALID | CTL_WORDS(o - plane) | CTL_ALPHA_EXPAND | CTL_RGB_EXPAND
               | CTL_FORMAT(FMT_RGBA8888) | CTL_PIXEL_ORDER(hvs_gen == 4 ? ORDER_VC4_ARGB_BYTES : ORDER_BGRA));
    for (uint32_t i = first; i < n; i++) dl_wr(o++, dl_rd(base + i));     /* mouse pointer, overlays */
    dl_wr(o++, LIST_END);
}

static int win_mode, win_x, win_y, win_w, win_h;
static int cur_is_windowed, cur_x, cur_y, cur_w, cur_h;
static int cur_black;       /* my live list is the empty one (RGB port only) */
/* FRF_RUN_RTG_ASL_BRIDGE_V0_9: P96 can install an external HVS list before
 * the Amiga-side RUN monitor has observed the screen-front change.  Give that
 * external list three complete presentation calls of grace rather than
 * immediately overwriting it.  The monitor then makes ownership explicit. */
static unsigned program_external_grace;

static void show(uintptr_t frame_phys)
{
    uint32_t live = reg_rd(REG_DISPLIST1);
    if (aga_program_mode && cur_list &&
        live != LIST_A && live != LIST_B && !aga_program_rtg_yield) {
        saved_list = live;
        if (program_external_grace++ < 3u) return;
    } else {
        program_external_grace = 0u;
    }
    int same_geometry = cur_is_windowed == win_mode && cur_x == win_x && cur_y == win_y && cur_w == win_w && cur_h == win_h
                        && cur_zoom_gen == zoom_gen;
    if (cur_list && live == cur_list && same_geometry && !cur_black) {
        /* page flip only; the windowed list shows the whole frame */
        dl_wr(ptr0_word, 0xc0000000UL | (uint32_t)(frame_phys + (cur_is_windowed ? win_off() : crop_off)));
        return;
    }
    /* someone else's list is live: remember it to hand back / build on */
    if (live != LIST_A && live != LIST_B) saved_list = live;
    if (hvs_gen == 4) {                       /* the VC6 pointer probe's counters are free here */
        aga_diag_set(AGA_D_PTR_IN_LIST, saved_list);
        aga_diag_set(AGA_D_PTR_IN_PLANES, list_len(saved_list));
        aga_diag_set(AGA_D_PTR_IN_CTL, dl_rd(saved_list));
        aga_diag_set(AGA_D_PTR_IN_POS0, dl_rd(saved_list + 1));
        aga_diag_set(AGA_D_PTR_IN_IMAGE, dl_rd(saved_list + 4));
    }
    if (AGA_PROBES_ON && !cur_list) ptr_probe(saved_list, AGA_D_PTR_IN_LIST);   /* the pointer as found */
    if (AGA_PI3_BUILD && AGA_PROBES_ON && !dl_borrowed) dl_map_log("[AGA] dlist@show");
    dl_borrow();            /* before the first write into words not mine */
    uint32_t block = (cur_list == LIST_A) ? LIST_B : LIST_A;
    /* two rebuilds inside one display frame would write into the list the
       HVS is still scanning; wait for it to move to the current one first */
    if (AGA_PI3_BUILD && cur_list && reg_rd(REG_DISPLACT1) == block) wait_latched(cur_list, 25000);
    if (win_mode && list_len(saved_list) > 0)
        build_windowed_list(block, saved_list, frame_phys, win_x, win_y, win_w, win_h);
    else
        build_list(block, frame_phys);
    reg_wr(REG_DISPLIST1, block);
    cur_list = block;
    cur_black = 0;
    cur_is_windowed = win_mode; cur_x = win_x; cur_y = win_y; cur_w = win_w; cur_h = win_h;
    cur_zoom_gen = zoom_gen;
}

/* RGB port only: HDMI black for the game. My list is then the empty one -
   just the end word - and with no plane in it the HVS shows its background,
   the black the letterbox bars have always been. Same switch as show() (the
   block not live, the Pi 3's latch wait), so hide() hands the driver's list
   back afterwards just as it does for a picture. */
static void show_black(void)
{
    uint32_t live = reg_rd(REG_DISPLIST1);
    if (cur_black && cur_list && live == cur_list) return;
    if (live != LIST_A && live != LIST_B) saved_list = live;
    dl_borrow();
    uint32_t block = (cur_list == LIST_A) ? LIST_B : LIST_A;
    if (AGA_PI3_BUILD && cur_list && reg_rd(REG_DISPLACT1) == block) wait_latched(cur_list, 25000);
    dl_wr(block, LIST_END);
    reg_wr(REG_DISPLIST1, block);
    cur_list = block;
    cur_black = 1;
}

static void hide(void)
{
    if (!cur_list) return;
    uint32_t live = reg_rd(REG_DISPLIST1);
    /* Hand the driver's list back whenever mine was the one shown. Used to be
       conditional on the register reading back my address, and a Pi 3 sat
       there black as hell after the first game it ever displayed (2026-09-14)
       - a read that
       does not match must not leave the HVS on a plane whose frame is about
       to stop. Only a live list that is neither of mine (the driver re-panned
       meanwhile) is left alone. */
    if (live == cur_list || live == LIST_A || live == LIST_B) reg_wr(REG_DISPLIST1, saved_list);
    aga_diag_log(live == cur_list ? "[AGA] HVS: handed the driver's list back" : "[AGA] HVS: live list was not ours at hide");
    if (hvs_gen == 4) {
        aga_diag_set(AGA_D_PTR_OUT_LIST, live);
        aga_diag_set(AGA_D_PTR_OUT_PLANES, list_len(saved_list));
        aga_diag_set(AGA_D_PTR_OUT_CTL, dl_rd(saved_list));
        aga_diag_set(AGA_D_PTR_OUT_POS0, dl_rd(saved_list + 1));
        aga_diag_set(AGA_D_PTR_OUT_IMAGE, dl_rd(saved_list + 4));
        int r = fw_blank(0);
        aga_diag_set(AGA_D_PTR_NOW_LIST, reg_rd(REG_DISPLIST1));
        aga_diag_set(AGA_D_PTR_NOW_PLANES, (uint32_t)r);
        aga_diag_log(r < 0 ? "[AGA] HVS: firmware unblank failed" : "[AGA] HVS: firmware unblank sent");
    }
    cur_list = 0;
    cur_black = 0;
    program_external_grace = 0u;
    /* Only after the HVS is scanning the driver's list again, never while it
       is still walking mine. This used to be a comment and no wait: on the
       Pi 3 the restored words are garbage, the scaler parsed them for the
       rest of the frame, hung, and never reached the frame start where it
       latches the new address - black desktop, line counter frozen. */
    if (AGA_PI3_BUILD) {
        uint64_t t0 = cnt_now();
        int ok = wait_latched(saved_list, 60000);
        uint64_t f; __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
        aga_diag_set(AGA_D_WATCH_LATCH_US, (uint32_t)(((cnt_now() - t0) * 1000000u) / f));
        aga_diag_log(ok ? "[AGA] HVS: driver's list latched, ours released" : "[AGA] HVS: driver's list NOT latched in 60 ms");
    }
    dl_return();
    if (AGA_PROBES_ON) ptr_probe(reg_rd(REG_DISPLIST1), AGA_D_PTR_OUT_LIST);      /* the pointer as I left it */
    if (AGA_PI3_BUILD && AGA_PROBES_ON) {
        dl_map_log("[AGA] dlist@hide");
        dl_words_log("[AGA] handed-back words", saved_list);
        watch_arm();
    }
}

/* Sandbox leave / watchdog park. The loop stops presenting, but nothing told
   the HVS to stop SHOWING - so the last frame stayed on top of the desktop.
   Invisible while the last frame was always a hidden one; the moment the
   overlay made it a black frame with digits on it, a machine that had left
   the sandbox cleanly looked wedged, counters frozen at whatever they read on
   the way out. */
void aga_video_hide(void) { if (video_ok) hide(); }

/* Live read, from the diagnostic dump path: whatever the HVS is scanning
   right now, sandbox or not. Run agastat while the pointer is invisible and
   these counters are the state on screen. Reads only. */
void aga_video_probe_pointer(void)
{
    if (video_ok) ptr_probe(reg_rd(REG_DISPLIST1), AGA_D_PTR_NOW_LIST);
}
volatile int aga_overlay_idle = 0;   /* show the overlay on a blank plane while the sandbox idles */

/* Called from the chipset loop (core 3) once per completed frame. */
void aga_video_set_window(int mode, int x, int y, int w, int h)
{
    win_mode = mode; win_x = x; win_y = y; win_w = w; win_h = h;
}

/* ---- debug overlay --------------------------------------------------------
 * When a game wedges, AmigaOS is gone and caffed cannot answer - but the
 * chipset loop keeps presenting frames, so the screen is the only channel
 * left. And every way out of a wedge (Ctrl-Amiga-Amiga included, measured
 * 2026-09-07) resets the Pi and wipes the counters, which is why two Banshee
 * runs in a row told me not a damn thing. So: draw the numbers into the
 * frame and photograph them.
 *
 * Seven-segment rather than a font: sixteen glyphs out of a sixteen-byte
 * table and four rectangles, no font data to carry around.
 */
#define OVL_ROWS 12
static volatile uint32_t ovl_val[OVL_ROWS];
#ifdef AGA_DIAG
static volatile int      ovl_on = 1;      /* diag builds: on, to photograph a wedge */
#else
static volatile int      ovl_on = 0;      /* the build people play: a clean picture */
#endif

void aga_video_overlay(int row, uint32_t v) { if ((unsigned)row < OVL_ROWS) ovl_val[row] = v; }
void aga_video_overlay_enable(int on)       { ovl_on = on; }

/* bit 0..6 = segments a,b,c,d,e,f,g */
static const uint8_t seg7[16] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
    0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71,
};

#define DW 10          /* digit cell width  */
#define DH 18          /* digit cell height */
#define DT 2           /* segment thickness */

static void ovl_fill(uint32_t *dst, int x, int y, int w, int h, uint32_t col)
{
    if (x < 0 || y < 0 || x + w > AGA_OUT_W || y + h > AGA_OUT_H) return;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            dst[(y + j) * AGA_OUT_W + (x + i)] = col;      /* native, like the core's pixels */
}

static void ovl_digit(uint32_t *dst, int x, int y, int d, uint32_t col)
{
    int s = seg7[d & 15], half = (DH - 3 * DT) / 2;
    if (s & 0x01) ovl_fill(dst, x + DT,      y,                     DW - 2 * DT, DT,   col); /* a */
    if (s & 0x02) ovl_fill(dst, x + DW - DT, y + DT,                DT,          half, col); /* b */
    if (s & 0x04) ovl_fill(dst, x + DW - DT, y + 2 * DT + half,     DT,          half, col); /* c */
    if (s & 0x08) ovl_fill(dst, x + DT,      y + 2 * DT + 2 * half, DW - 2 * DT, DT,   col); /* d */
    if (s & 0x10) ovl_fill(dst, x,           y + 2 * DT + half,     DT,          half, col); /* e */
    if (s & 0x20) ovl_fill(dst, x,           y + DT,                DT,          half, col); /* f */
    if (s & 0x40) ovl_fill(dst, x + DT,      y + DT + half,         DW - 2 * DT, DT,   col); /* g */
}

static void ovl_draw(uint32_t *dst)
{
    const int x0 = 8, y0 = 8, pitch = DH + 6;
    ovl_fill(dst, x0 - 4, y0 - 4, 8 * (DW + 2) + 8, OVL_ROWS * pitch + 8, 0xFF000000u);
    for (int r = 0; r < OVL_ROWS; r++) {
        uint32_t v = ovl_val[r];
        /* row 0 is the one that matters most, so make it stand out */
        uint32_t col = 0xFF000000u | (r == 0 ? 0x00FF6060u : 0x0000FF00u);
        for (int d = 0; d < 8; d++)
            ovl_digit(dst, x0 + d * (DW + 2), y0 + r * pitch, (v >> ((7 - d) * 4)) & 0xF, col);
    }
}

/* ---- the Position screen ------------------------------------------------------
 * agaboot POSITION (Chipset menu - RTG Image - Position...) moves the picture
 * over this. RGB2RTG opens a native screen for it - there the Amiga's own
 * output is what HDMI shows; here the desktop's native screens never reach
 * HDMI at all, so the kernel draws the pattern into the frame where a
 * standard PAL screen lands (DIWSTRT $2C81: 640 x 256 from column 114, line
 * 18) and shows it through the current size, look and position. The rest of
 * the frame - the overscan a game may use - is dark blue, so its edges show
 * too. Grid, border, corner marks and centre as on RGB2RTG's screen; the two
 * offsets, right and down, in the overlay's digits. agaboot keeps the window
 * that takes the keys and the mouse; the desktop nobody can see meanwhile.
 * Never while the sandbox is up: a game or the system-wide desktop owns the
 * plane then, and a move shows on the live picture instead. */
#define CAL_X0  114
#define CAL_Y0  18
#define CAL_W   640
#define CAL_H   256
static volatile int calib_on;

static void cal_hline(uint32_t *d, int x0, int x1, int y, uint32_t c) { ovl_fill(d, x0, y, x1 - x0 + 1, 1, c); }
static void cal_vline(uint32_t *d, int x, int y0, int y1, uint32_t c) { ovl_fill(d, x, y0, 1, y1 - y0 + 1, c); }

/* sign and up to three digits, right-aligned in four cells */
static void cal_number(uint32_t *d, int x, int y, int v, uint32_t col)
{
    int a = v < 0 ? -v : v, half = (DH - 3 * DT) / 2;
    if (a > 999) a = 999;
    if (v) {
        ovl_fill(d, x + DT, y + DT + half, DW - 2 * DT, DT, col);                   /* minus: segment g */
        if (v > 0) ovl_fill(d, x + DW / 2 - DT / 2, y + DT + half / 2, DT, half + DT, col);   /* plus: and an upright */
    }
    for (int i = 3; i >= 1; i--) {
        ovl_digit(d, x + i * (DW + 2), y, a % 10, col);
        a /= 10;
        if (!a) break;
    }
}

static void calib_draw(uint32_t *d)
{
    const uint32_t outside = 0xFF101830u, black = 0xFF000000u, grid = 0xFF404050u,
                   white = 0xFFFFFFFFu, orange = 0xFFFF9900u;
    for (int i = 0; i < AGA_OUT_W * AGA_OUT_H; i++) d[i] = outside;
    ovl_fill(d, CAL_X0, CAL_Y0, CAL_W, CAL_H, black);
    for (int x = 32; x < CAL_W; x += 32) cal_vline(d, CAL_X0 + x, CAL_Y0, CAL_Y0 + CAL_H - 1, grid);
    for (int y = 32; y < CAL_H; y += 32) cal_hline(d, CAL_X0, CAL_X0 + CAL_W - 1, CAL_Y0 + y, grid);
    for (int k = 0; k < 2; k++) {                  /* the standard area's border, two pixels */
        cal_hline(d, CAL_X0 + k, CAL_X0 + CAL_W - 1 - k, CAL_Y0 + k, white);
        cal_hline(d, CAL_X0 + k, CAL_X0 + CAL_W - 1 - k, CAL_Y0 + CAL_H - 1 - k, white);
        cal_vline(d, CAL_X0 + k, CAL_Y0 + k, CAL_Y0 + CAL_H - 1 - k, white);
        cal_vline(d, CAL_X0 + CAL_W - 1 - k, CAL_Y0 + k, CAL_Y0 + CAL_H - 1 - k, white);
    }
    for (int k = 0; k < 4; k++) {                  /* corner marks, eight pixels in */
        int cx = CAL_X0 + ((k & 1) ? CAL_W - 9 : 8), cy = CAL_Y0 + ((k & 2) ? CAL_H - 9 : 8);
        int hx = (k & 1) ? cx - 40 : cx, vy = (k & 2) ? cy - 20 : cy;
        cal_hline(d, hx, hx + 40, cy, orange);
        cal_vline(d, cx, vy, vy + 20, orange);
    }
    cal_hline(d, CAL_X0 + 300, CAL_X0 + 340, CAL_Y0 + CAL_H / 2, orange);          /* the centre */
    cal_vline(d, CAL_X0 + 320, CAL_Y0 + CAL_H / 2 - 20, CAL_Y0 + CAL_H / 2 + 20, orange);

    /* the offsets, as agaboot says them: an arrow right and its number, an
       arrow down and its number, on black so the grid does not cross them */
    int y = CAL_Y0 + 80, x = CAL_X0 + 320 - 80, mid = y + DH / 2;
    ovl_fill(d, x - 8, y - 6, 176, DH + 12, black);
    cal_hline(d, x, x + 12, mid, white);
    for (int k = 1; k <= 4; k++) { ovl_fill(d, x + 12 - k, mid - k, 1, 1, white); ovl_fill(d, x + 12 - k, mid + k, 1, 1, white); }
    cal_number(d, x + 18, y, pos_x, orange);
    x += 18 + 4 * (DW + 2) + 16;
    cal_vline(d, x + 6, y + 2, y + DH - 3, white);
    for (int k = 1; k <= 4; k++) { ovl_fill(d, x + 6 - k, y + DH - 3 - k, 1, 1, white); ovl_fill(d, x + 6 + k, y + DH - 3 - k, 1, 1, white); }
    cal_number(d, x + 16, y, pos_y, orange);
}

static void calib_show(void)
{
    int p = fb_page ^ 1;
    uint32_t *d = (uint32_t *)(fb_va + (uintptr_t)p * FB_BYTES);
    calib_draw(d);
    show(fb_phys + (uintptr_t)p * FB_BYTES);
    fb_page = p;
}

/* $5931 on, $5930 off. From the abort handler on core 0, like every control
   word; with the sandbox down core 3 does not present, so the pages and the
   lists are mine to use here. */
void aga_video_calibrate(int on)
{
    if (!video_ok) return;
    if (!on) {
        if (!calib_on) return;
        calib_on = 0;
        if (!aga_sandbox_active) hide();
        return;
    }
    if (aga_sandbox_active) return;
    calib_on = 1;
    /* the pattern is one PAL page: whatever the last game left the frame
       state at - woven, NTSC - the Position screen is framed as a PAL one */
    if (frame_woven || frame_ntsc) aga_video_set_frame(0, 0, 0);
    calib_show();
}

static void calib_refresh(void)
{
    if (calib_on && video_ok && !aga_sandbox_active) calib_show();
}

void aga_video_present(const uint32_t *frame, int native_active)
{
    if (!video_ok) return;
    calib_on = 0;      /* the sandbox has the pages now: a Position screen left up is over */
    /* No native display. Normally hide the plane and let the RTG desktop show
       through - and that is what the "grey screen" has been all along: not my
       output at all, but P96's screen sitting blank after WHDLoad took the
       machine off AmigaOS. Which also means the overlay never drew, because I
       returned here first.

       When the sandbox is up that is the case worth looking at, so a black
       plane with the numbers on it goes up instead. Outside the sandbox
       nothing changes and the desktop is untouched. */
    if (!native_active) {
        /* Default: hide. My display list REPLACES the HVS list, so while the
           plane is up the RTG desktop is not drawn at all - and that hid
           WHDLoad's own splash menu, whose Start button nobody could click.
           The idle overlay is opt-in (agaboot OVERLAY ON, $5F01) for when a
           game hangs without ever drawing. */
        if (!(ovl_on && aga_sandbox_active && aga_overlay_idle)) { hide(); return; }
        if (frame_woven) aga_video_set_frame(0, 0, frame_ntsc);   /* the digits go on one page */
        /* TRANSPARENT, not black. The plane is set up with alpha mode
           FIXED_NONZERO (POS2_ALPHA_FIXED), so a pixel whose alpha byte is
           zero is not drawn and the RTG desktop shows through; the overlay
           box is opaque and stays readable. A black plane hid a WHDLoad
           requester behind the digits and cost a power-cut to find. */
        int p = fb_page ^ 1;
        uint32_t *d = (uint32_t *)(fb_va + (uintptr_t)p * FB_BYTES);
        for (int i = 0; i < AGA_OUT_W * AGA_OUT_H; i++) d[i] = 0;
        ovl_draw(d);
        show(fb_phys + (uintptr_t)p * FB_BYTES);
        fb_page = p;
        return;
    }

    /* The core rendered this frame straight into one of my two pages (see
       aga_set_framebuffers): no copy, and the pages are uncached, so no
       flush either. Used to be 900 KB read, 900 KB written and 900 KB of
       cache cleaned per frame - 1.2 ms on a Pi 4 and, on a Pi 3, the working
       set the game's chip RAM traffic evicted. Stupid way to spend a frame. */
    int page = (frame == (const uint32_t *)(fb_va + FB_BYTES)) ? 1 : 0;
    uint32_t *dst = (uint32_t *)(fb_va + (uintptr_t)page * FB_BYTES);
    /* the RGB port's picture: the frame, or of a woven one - both pages as
       one, from the first - its own field, every other row */
    const uint32_t *rgb = dst;
    int rgb_pitch = AGA_OUT_W;
    if (frame_woven) {
        page = 0;
        dst = (uint32_t *)fb_va;
        rgb = (const uint32_t *)(fb_va + (uintptr_t)frame_row * AGA_OUT_W * 4);
        rgb_pitch = 2 * AGA_OUT_W;
    }
    /* FRF_RUN_RTG_ASL_BRIDGE_V0_9
     * Keep the virtual AGA program and RGB-port HAM6 stream alive, but restore
     * the P96/RTG HVS list whenever the front Intuition screen is RTG.  No
     * sandbox leave, no Chip RAM copy-back and no chipset reset occur here. */
    if (aga_program_mode && aga_program_rtg_yield) {
        hide();
        fb_page = page;
        aga_rgbout_frame(rgb, rgb_pitch);
        return;
    }
    if (aga_rgbout_hdmi_off()) {
        /* the game on the RGB port only: the frame still goes to core 1 */
        show_black();
        fb_page = page;
        aga_rgbout_frame(rgb, rgb_pitch);
        return;
    }
    if (ovl_on && !frame_woven) ovl_draw(dst);     /* the digits assume one page */
    show(fb_phys + (uintptr_t)page * FB_BYTES);
    fb_page = page;
    aga_rgbout_frame(rgb, rgb_pitch);   /* and to the RGB port as HAM6, when a game has it on (core 1) */
}

/* ---- mode switch: reboot the Pi, optionally with the firmware's one-shot
   tryboot flag, so tryboot.txt (the AGA configuration) is used once -------- */
#ifdef PISTORM_CLASSIC
/* The classic protocol keeps its reset inline in the housekeeper and exports
   no pi_reset(), so do the same watchdog sequence it uses
   (ps_classic_protocol.c, the PIN_RESET branch). */
#define PM_RSTC         ((volatile unsigned int *)(0xf2000000 + 0x0010001c))
#define PM_RSTS         ((volatile unsigned int *)(0xf2000000 + 0x00100020))
#define PM_WDOG         ((volatile unsigned int *)(0xf2000000 + 0x00100024))
#define PM_WDOG_MAGIC   0x5a000000
#define PM_RSTC_FULLRST 0x00000020
static void pi_reset(void)
{
    unsigned int r = LE32(*PM_RSTS);
    r &= ~0xfffffaaau;                       /* boot from partition 0 */
    *PM_RSTS = LE32(PM_WDOG_MAGIC | r);
    *PM_WDOG = LE32(PM_WDOG_MAGIC | 10);
    *PM_RSTC = LE32(PM_WDOG_MAGIC | PM_RSTC_FULLRST);
    for (;;) { }
}
#else
extern void pi_reset(void);
#endif

void aga_reboot(int tryboot)
{
    aga_diag_inc(AGA_D_REBOOTS);
    if (tryboot) {
        int c = 1;
        req[c++] = 0;
        req[c++] = LE32(0x38064); req[c++] = LE32(4); req[c++] = 0;   /* SET_REBOOT_FLAGS */
        req[c++] = LE32(1);                                           /* bit 0 = tryboot */
        req[c++] = 0;
        req[0] = LE32(c << 2);
        mbox_call();
        kprintf("[AGA] tryboot flag set, rebooting into AGA mode\n");
    } else {
        kprintf("[AGA] rebooting into ECS mode\n");
    }
    pi_reset();
}
