/* agaboot - switch the PiStorm between AGA and ECS mode from the desktop.
 *
 *   agaboot AGA [ASK]   reboot the Pi with the firmware's one-shot "tryboot"
 *                       flag, so the next boot uses tryboot.txt (AGA) once
 *   agaboot ECS [ASK]   plain Pi reboot: config.txt (ECS) as usual
 *   agaboot MODE        print the active mode; rc 0 = ECS, rc 5 = AGA
 *   agaboot SANDBOX ON  (ECS boot) switch the running machine onto the virtual
 *                       AGA chipset for a WHDLoad game: Emu68 copies the real
 *                       chip RAM into the virtual one and routes the custom
 *                       registers to the emulated chipset; graphics.library is
 *                       told the machine is AGA (ChipRevBits0) so AGA slaves pass
 *   agaboot SANDBOX OFF back to the real chipset (WHDLoad has restored the OS)
 *   agaboot SANDBOX ?   print the sandbox state
 *   agaboot RUN program [args]
 *                       one ordinary AGA program (not a WHDLoad game) on the
 *                       emulated chipset: sandbox in before it starts, out
 *                       when it ends
 *   agaboot ECSGAMES AUTO|ON|OFF|ASK
 *                       which chipset the sandbox presents. AUTO (default)
 *                       reads the WHDLoad slave in the game's own directory:
 *                       an ECS/OCS game gets an ECS Denise, which is what
 *                       stops its palette coming out dark; anything wanting
 *                       AGA, or cannot be judged, gets AGA. ON/OFF force one
 *                       for every game
 *   agaboot MENU        add/refresh the "Chipset" title - the "AGA toggle"
 *                       requester (Automatic / ECS mode / off), "RTG Image",
 *                       "RGB port", "System wide", then "About" - in the
 *                       desktop menus: the Dopus Magellan user menu
 *                       (DOpus5:Buttons/user menu) and S:ToolsDaemon.menu,
 *                       whichever exist. Run it at boot from S:User-Startup,
 *                       before Dopus/ToolsDaemon start
 *
 * ASK pops a requester first, and does sweet fuck-all if the requested mode
 * is already active. The switch is a word written to the AGA-PISTORM control
 * register $DFF1F2, which the patched Emu68 recognises in both modes; on a
 * stock Emu68 the write is harmless and nothing happens. The active mode is
 * read from DENISEID ($DFF07C): $F8 = Lisa (AGA).
 *   agaboot ABOUT       who made it, and the licences, in a small window
 *   agaboot ZOOM ASK    the RTG Image window: the picture's size, look (sharp,
 *                       smooth, TV) and Position... (picture.c)
 *   agaboot ZOOM <words>, POSITION   the same from a Shell
 *   agaboot RGBPORT HAM6|ONLY|OFF [X=n] [Y=n] | POSITION | ASK
 *                       the game's picture on the Amiga's own RGB port as
 *                       HAM6, next to HDMI or (ONLY) with HDMI black, moved
 *                       by X/Y; off by default. ASK is the Chipset menu's RGB
 *                       port window (rgbport.c); the kernel's core 1 draws it
 *                       (aga_rgbout.c)
 * Build: tools/agaboot/build.sh (agaboot.c dopusmenu.c setup.c pointer.c picture.c)
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/dosextens.h>      /* FileInfoBlock, DOS_FIB: the slave scan */
#include <proto/intuition.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define AGA_CTRL  (*(volatile UWORD *)0xDFF1F2)
#define AGA_RING  (*(volatile ULONG *)0xDFF1EA)   /* hand the audio ring to Emu68 */
/* The kernel's diagnostic counters, as agastat reads them: select, then two
   words. The two below say which Pi the kernel was built for and which one
   it found; arm/aga_diag.c pins their indices with a _Static_assert. */
#define DIAG_SEL_W    (*(volatile UWORD *)0xDFF1E8)
#define DIAG_DAT_W    (*(volatile UWORD *)0xDFF1EA)
#define D_BUILD_BOARD 147
#define D_RUN_BOARD   148
#define RING_BYTES 8192                            /* four 2 KB Paula loops */
#define RING_VAR  "AGA_AUDIORING"                  /* ENV: the buffer, so OFF can free it */
/* HAM6 on the RGB port - the setting, the chip RAM lent for it, Position -
   lives in rgbport.c */
#include "rgbport.h"
#define DENISEID  (*(volatile UWORD *)0xDFF07C)
#define MAGIC_AGA 0xA6A1
#define MAGIC_ECS 0xEC50
#define MAGIC_SANDBOX_ON  0x5A0B
#define MAGIC_SANDBOX_GAME 0x5A0C   /* same entry, but for a WHDLoad game */
#define MAGIC_SANDBOX_PROGRAM 0x5A0D /* FRF_AGS2_RUN_DEFERRED_V0_1: RUN, defer physical RGB until native frames */
#define MAGIC_PROGRAM_RTG_RESUME 0x5A10 /* FRF_RUN_RTG_ASL_BRIDGE_V0_9: virtual AGA may own HDMI */
#define MAGIC_PROGRAM_RTG_YIELD  0x5A11 /* FRF_RUN_RTG_ASL_BRIDGE_V0_9: P96 owns HDMI; AGA keeps running */
#define MAGIC_SANDBOX_OFF 0x5A0F

/* Which entry word `sandbox("ON")` sends. The two differ in one thing: a game
   gets the real Paula's EXTER left alone - WHDLoad installs the game's own
   vector table and a game only fills in the levels it uses. Forcing EXTER on
   (the desktop needs it, or the CIAs go silent) was a shit idea for games: it
   sent ClockwiserAGA through a zero level-6 vector into address 0. */
static UWORD enter_magic = MAGIC_SANDBOX_ON;

/* The HDMI picture - how much of the frame fills the screen, look, position -
   lives in picture.c, kept in ENV(ARC):AGA_ZOOM. Every entry sends it, so a
   desktop at 640x256 does not bleed into a game: command line wins, then
   ENV:AGA_ZOOM, then the entry's default size - 640x256 for the system-wide
   desktop, FULL for a game. */
#include "picture.h"
static const char *zoom_req;               /* SANDBOX ON / SYSTEMWIDE words, or NULL */
static int zoom_default = 0;
/* the words after a command, as one string: "ZOOM 640x256 SHARP" */
static const char *args_from(int argc, char **argv, int first)
{
    static char buf[PICTURE_TEXT];
    buf[0] = 0;
    for (int i = first; i < argc; i++) {
        if (strlen(buf) + strlen(argv[i]) + 2 >= sizeof buf) break;
        if (buf[0]) strcat(buf, " ");
        strcat(buf, argv[i]);
    }
    return buf;
}
/* SANDBOX AUTO: the game starting - its drawer's name - for a picture of its
   own (picture_load_game), which it then gets instead of the all-games one */
static char entry_game[32];
static void picture_for_entry(struct aga_picture *p)
{
    picture_load(p, zoom_default);
    if (entry_game[0]) picture_load_game(p, entry_game);
    if (zoom_req) picture_parse(zoom_req, p);
}
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#define CUSTOM (*(volatile struct Custom *)0xDFF000)

#define GAMEMODE_VAR "AGA_GAMEMODE"        /* ENV: 0 = leave the CIAs as the OS left them */
#define SCR_VAR     "AGA_SETCHIPREV"      /* ENV: graphics' SetChipRev vector while the stub is in */
#define STUB_VAR    "AGA_SCRSTUB"         /* ENV: the stub's memory, freed at OFF */
#define LVO_SetChipRev (-888)
#define CHIPREV_VAR "AGA_CHIPREV"          /* ENV: saved ChipRevBits0 while sandboxed */
/* ENVARC:, survives a reboot. The WHDLoad hook runs `SANDBOX AUTO`, which
   does nothing unless this is set: clear means every game runs on the real
   chipset as it did before this project existed - how the machine should damn
   well sit when nobody is debugging it. */
#define ARM_VAR   "AGA_SANDBOX"
static int armed(void);   /* defined below, used by the menu writers */
#define GFXF_AA (0x04 | 0x08 | 0x10)       /* AA_ALICE | AA_LISA | AA_MLISA */

/* FRF_RUN_OS_AA_V0_6
 *
 * A PROGRAM/RUN child is an ordinary Intuition application, not a WHDLoad
 * slave.  Merely poking ChipRevBits0/MemType is enough for ReqAGA checks but
 * is NOT equivalent to V39 graphics.library's SetChipRev(): the latter also
 * activates the AA display personality used by OpenScreen()/BestModeIDA().
 *
 * We therefore allow the real SetChipRev(AA) exactly once, after the virtual
 * chipset is already live, and then put the proven SetChipRev stub back in.
 * Before doing that we snapshot the public graphics.library personality fields
 * which the old P96 pointer investigation showed can survive an AA transition.
 * On RUN exit we restore the real SetChipRev vector, explicitly ask V39 for the
 * saved pre-RUN chipset personality while the virtual hardware is still live,
 * restore the snapshot, and only THEN hand the machine back to the real chips.
 */
struct run_gfx_state {
    UBYTE chiprev, memtype;
    UWORD system_bplcon0;
    UWORD sprite_width, sprite_fmode, default_sprite_width;
    BYTE soft_sprites, arraywidth, spr_move_disable;
    UBYTE sprite_reserved, want_chips, board_mem_type, bugs;
    ULONG color_mask;
    UWORD monitor_flags;
    UBYTE scan_doubled_sprites, bp3bits, ext_sprites;
    UWORD gfx_flags;
    UBYTE *bwshifts;
    UWORD *strt_fetch_masks, *stop_fetch_masks, *overrun;
    WORD *real_stops;
};
static struct run_gfx_state run_gfx_saved;
static int run_gfx_saved_valid;

#define MENU_FILE  "S:ToolsDaemon.menu"
#define MENU_TAG   "TITLE Chipset"          /* the block this program owns in the menu file */
#define DOPUS_MENU "DOpus5:Buttons/user menu"
#define DOPUS_BAK  "DOpus5:Buttons/user menu.pre-aga"

int dopus_menu_update(const char *path, const char *title, const char *label_ecs, const char *cmd_ecs,
                      const char *label_aga, const char *cmd_aga,
                      const char *const *extra, int n_extra);               /* dopusmenu.c */

/* The Chipset menu is ONE item. The emulated AGA chipset only makes sense with
   the desktop on RTG, which is how CaffeineOS runs, so the machine-mode
   reboots and ADF boots nobody should pick are gone - good riddance. The item
   opens a requester with the state and the three answers worth having:
   Automatic, ECS mode, off. A second chipset item was tried and removed - two
   switches side by side, leave one set and it silently breaks the other; that
   is how AGA games ended up with ECS colours. Every command is still in the
   Shell (agaboot ECS|AGA, agadisk). */
#define MENU_LABEL "AGA toggle"
#define MENU_CMD   "C:agaboot AGAGAMES ASK"
/* The second item only credits people and lists licences. It changes no
   state, so it can never become the second switch above. */
#define ABOUT_LABEL "About"
#define ABOUT_CMD   "C:agaboot ABOUT"
/* The third item hands the WHOLE machine to the emulated chipset, desktop and
   all, not just WHDLoad games. It is `agaboot SANDBOX ON`, which has frozen
   machines here; it stays in the menu only because people run it from a Shell
   anyway and report most things work. The label warns, and picking it asks
   again first. */
#define SYSW_LABEL  "System wide"
#define SYSW_CMD    "C:agaboot SYSTEMWIDE ASK"
/* Chipset menu - RTG Image: how much of the frame fills the screen, crisp or
   smooth pixels; asked in two requesters and saved as ENVARC:AGA_ZOOM */
#define PIC_LABEL   "RTG Image"
#define PIC_CMD     "C:agaboot ZOOM ASK"
/* Chipset menu - RGB port: the game's picture on the Amiga's own RGB port as
   well, as HAM6 (off by default); a requester, like the AGA toggle */
#define RGB_LABEL   "RGB port"
#define RGB_CMD     "C:agaboot RGBPORT ASK"
#define AGA_PISTORM_VERSION "1.110"
#define FRF_RUN_DEFERRED_VERSION "0.1"
#define FRF_RUN_OS_AA_VERSION "0.6"
static const char frf_run_os_aa_id[] = "FRF RUN V39 SetChipRev AA personality v" FRF_RUN_OS_AA_VERSION;
static const char frf_run_deferred_id[] = "FRF AGS2 RUN deferred RGB handover v" FRF_RUN_DEFERRED_VERSION;
/* That item is a mode picker, not an on/off switch: Automatic, ECS mode,
   Turn off. The chipset matters because the emulated AGA is faithful -
   WinUAE's COLOR_WRITE does bit for bit what this does - yet some ECS games
   come out at a sixteenth brightness through it: something in the sandbox
   leaves BPLCON3's LOCT bit set, and every COLORxx write then lands in the
   low nibbles. A real A1200 does not do it (no OCS/ECS title in the snapshot
   corpus writes LOCT at all), so the writer is somewhere in this code, the
   sneaky bastard, and I still have no idea where.
   Until it is found, an ECS Denise - no LOCT, no colour bank, no sprite
   colour offset - hands the palette over whole. Normally the slave decides
   per game and this item just says so; it exists for the game the slave gets
   wrong, either direction. */

static int file_exists(const char *path)
{
    BPTR l = Lock((STRPTR)path, ACCESS_READ);
    if (l) UnLock(l);
    return l != 0;
}

static void copy_file(const char *from, const char *to)
{
    static char buf[8192];
    BPTR i = Open((STRPTR)from, MODE_OLDFILE), o = i ? Open((STRPTR)to, MODE_NEWFILE) : 0;
    if (i && o) { long n; while ((n = Read(i, buf, sizeof buf)) > 0) Write(o, buf, n); }
    if (i) Close(i);
    if (o) Close(o);
}

struct IntuitionBase *IntuitionBase;


int aga_active(void)                        /* also picture.c's */
{
    int lisa = 0;
    for (int i = 0; i < 4; i++)                 /* the id is stable on Lisa, floating on OCS */
        if ((DENISEID & 0xFF) == 0xF8) lisa++;
    return lisa == 4;
}

static int ask(const char *text)
{
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"AGA-PISTORM",
                             (UBYTE *)text, (UBYTE *)"Reboot now|Cancel" };
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    if (!IntuitionBase) return 1;
    int r = EasyRequestArgs(NULL, &es, NULL, NULL);
    CloseLibrary((struct Library *)IntuitionBase);
    return r == 1;
}

static int write_menu(const char *path, int remove)
{
    static char buf[16384];
    long len = 0;
    BPTR f = Open((STRPTR)path, MODE_OLDFILE);
    if (f) { len = Read(f, buf, sizeof buf - 1); Close(f); if (len < 0) len = 0; }
    buf[len] = 0;

    /* cut the previous block: from MENU_TAG up to the next TITLE or END */
    char *start = strstr(buf, MENU_TAG);
    if (start) {
        char *end = start + strlen(MENU_TAG);
        for (;;) {
            char *nl = strchr(end, '\n');
            if (!nl) { end = buf + strlen(buf); break; }
            end = nl + 1;
            if (!strncmp(end, "TITLE ", 6) || !strncmp(end, "END", 3)) break;
        }
        memmove(start, end, strlen(end) + 1);
    }
    /* insert before the final END (or append) */
    char *at = strstr(buf, "\nEND");
    at = at ? at + 1 : buf + strlen(buf);
    char block[512];
    if (remove) block[0] = 0;                    /* uninstall: the title just goes */
    else sprintf(block,
            MENU_TAG "\n"
            "\tITEM " MENU_LABEL "\n"
            "\t(CLI) 4096 " MENU_CMD "\n"
            "\tITEM " PIC_LABEL "\n"
            "\t(CLI) 4096 " PIC_CMD "\n"
            "\tITEM " RGB_LABEL "\n"
            "\t(CLI) 4096 " RGB_CMD "\n"
            "\tITEM " SYSW_LABEL "\n"
            "\t(CLI) 4096 " SYSW_CMD "\n"
            "\tITEM " ABOUT_LABEL "\n"
            "\t(CLI) 4096 " ABOUT_CMD "\n");
    char *rest = at;
    static char out[16384 + 512];
    long head = at - buf;
    memcpy(out, buf, head);
    strcpy(out + head, block);
    strcat(out, rest);

    f = Open((STRPTR)path, MODE_NEWFILE);
    if (!f) return 0;
    Write(f, out, strlen(out));
    Close(f);
    return 1;
}

#include <graphics/gfxbase.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <proto/graphics.h>
struct GfxBase *GfxBase;
int ptr_probe(const char *tag);      /* pointer.c */

/* The virtual chipset comes up with DMACON minus copper/bitplane/sprite
   (COP1LC is write-only, and copying it faithfully would run the copper from
   address 0). graphics.library switched those on at boot on the real chip and
   never touches the damn things again, so under the sandbox no OS copper list
   ever ran:
   DMACON $0250 forever, BPLCON0 never written: dmatest, of course, blank.
   The OS still keeps its copper pointer - copinit is the list it shows with
   no view. Point the virtual copper there and switch the channels on. A
   WHDLoad game overwrites all of it anyway. */
static void display_on(struct GfxBase *gb)
{
    Disable();
    CUSTOM.cop1lc = (ULONG)gb->copinit;
    CUSTOM.copjmp1 = 0;
    CUSTOM.dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE;
    Enable();
}

/* Give the audio ring back. Safe with none. Only ever after Emu68 was told to
   leave the sandbox (or refused to enter): aga_audio_stop() on the ARM side
   drops its pointer first, so there is no window with the chipset loop still
   streaming into freed memory. */
static void free_ring(void)
{
    char v[16];
    if (GetVar((STRPTR)RING_VAR, v, sizeof v, 0) <= 0) return;
    APTR ring = (APTR)strtoul(v, NULL, 10);
    if (ring) FreeMem(ring, RING_BYTES);
    DeleteVar((STRPTR)RING_VAR, GVF_GLOBAL_ONLY);
}

static int armed(void)
{
    char v[16];
    return GetVar((STRPTR)ARM_VAR, v, sizeof v, 0) > 0 && v[0] == '1';
}

static void arm_set(int on)
{
    if (on) {
        SetVar((STRPTR)ARM_VAR, (STRPTR)"1", -1, GVF_GLOBAL_ONLY);
        SetVar((STRPTR)ARM_VAR, (STRPTR)"1", -1, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
    } else {
        DeleteVar((STRPTR)ARM_VAR, GVF_GLOBAL_ONLY);
        DeleteVar((STRPTR)ARM_VAR, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
    }
}

/* ENVARC: like AGA_SANDBOX, so the choice survives a reboot. Read at sandbox
   entry and sent to the kernel as $5E00 (AGA) or $5E01 (ECS Denise). */
#define ECS_VAR "AGA_ECSMODE"

/* -1 = decide per game (the default), 0 = always AGA, 1 = always ECS. */
static int ecs_pref(void)
{
    char v[16];
    if (GetVar((STRPTR)ECS_VAR, v, sizeof v, 0) <= 0) return -1;
    if (v[0] == '1') return 1;
    if (v[0] == '0') return 0;
    return -1;
}

static void ecs_pref_set(int pref)
{
    if (pref < 0) {
        DeleteVar((STRPTR)ECS_VAR, GVF_GLOBAL_ONLY);
        DeleteVar((STRPTR)ECS_VAR, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
        return;
    }
    STRPTR v = (STRPTR)(pref ? "1" : "0");
    SetVar((STRPTR)ECS_VAR, v, -1, GVF_GLOBAL_ONLY);
    SetVar((STRPTR)ECS_VAR, v, -1, GVF_GLOBAL_ONLY | GVF_SAVE_VAR);
}

/* ---- which chipset does the game in this directory want? ------------------
   WHDLoad runs S:WHDLoad-Startup with the game's own directory current, so
   the slave about to start is right here.

   A slave declares one chipset fact: ws_Flags bit 5, WHDLF_ReqAGA ("abort if
   no AGA chipset"), at offset 10 from the "WHDLOADS" id, which itself follows
   ws_Security = $70FF4E75. That flag is a dependable YES and a shit NO: of
   the AGA titles to hand, CastlevaniaAGA and GhostsNGoblinsAGADemo both leave
   it clear. So the name gets a vote too, and ECS is chosen only when NEITHER
   says AGA.

   Every uncertain case lands on AGA, as this program did before any of this
   existed: an AGA game on ECS semantics is visibly wrong, while an ECS game
   on AGA semantics is at worst still dark - which "ECS mode" in the Chipset
   menu then fixes by hand. */
#define WHDL_REQAGA 0x0020

static int ci_eq(const char *s, const char *upper, int n)
{
    for (int i = 0; i < n; i++) {
        char a = s[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 32);
        if (a != upper[i]) return 0;
    }
    return 1;
}

static int name_says_aga(const char *n)
{
    int len = (int)strlen(n);
    for (int i = 0; i + 3 <= len; i++) {
        if (ci_eq(n + i, "AGA", 3)) return 1;
        if (i + 4 <= len && ci_eq(n + i, "CD32", 4)) return 1;
    }
    return 0;
}

/* 1 and *flags set if this really is a WHDLoad slave. */
static int slave_flags(const char *name, UWORD *flags)
{
    UBYTE buf[512];
    BPTR f = Open((STRPTR)name, MODE_OLDFILE);
    if (!f) return 0;
    long n = Read(f, buf, sizeof buf);
    Close(f);
    for (long i = 4; i + 12 <= n; i += 2) {         /* the header is word aligned */
        if (buf[i] != (UBYTE)'W' || buf[i+1] != (UBYTE)'H') continue;
        if (!ci_eq((const char *)(buf + i), "WHDLOADS", 8)) continue;
        if (buf[i-4] != 0x70 || buf[i-3] != 0xFF ||
            buf[i-2] != 0x4E || buf[i-1] != 0x75) continue;   /* ws_Security */
        *flags = (UWORD)(((UWORD)buf[i+10] << 8) | buf[i+11]);
        return 1;
    }
    return 0;
}

/* 1 = every slave here is an ECS/OCS game. 0 = one of them wants AGA, or
   there is nothing here to judge by. */
static int game_is_ecs(void)
{
    struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)"", ACCESS_READ);
    int found = 0, aga = 0;
    if (fib && l && Examine(l, fib)) {
        while (ExNext(l, fib)) {
            if (fib->fib_DirEntryType > 0) continue;            /* a drawer */
            int len = (int)strlen(fib->fib_FileName);
            if (len < 6 || !ci_eq(fib->fib_FileName + len - 6, ".SLAVE", 6)) continue;
            UWORD fl = 0;
            if (!slave_flags(fib->fib_FileName, &fl)) continue;
            found++;
            if ((fl & WHDL_REQAGA) || name_says_aga(fib->fib_FileName)) aga = 1;
        }
    }
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    return found && !aga;
}

/* The key a game's own picture is kept under (picture.h): the name of the
   drawer WHDLoad starts it in - the current one here, as above. One per
   installed game, whatever the hell its slaves are called, and the name the
   user sees on the desktop. */
static int game_key(char *key, int n)
{
    struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)"", ACCESS_READ);
    key[0] = 0;
    if (fib && l && Examine(l, fib)) {
        strncpy(key, fib->fib_FileName, n - 1);
        key[n - 1] = 0;
    }
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    return key[0] != 0;
}

static void run_gfx_snapshot(void)
{
    run_gfx_saved.chiprev = GfxBase->ChipRevBits0;
    run_gfx_saved.memtype = GfxBase->MemType;
    run_gfx_saved.system_bplcon0 = GfxBase->system_bplcon0;
    run_gfx_saved.sprite_reserved = GfxBase->SpriteReserved;
    run_gfx_saved.sprite_width = GfxBase->SpriteWidth;
    run_gfx_saved.sprite_fmode = GfxBase->SpriteFMode;
    run_gfx_saved.soft_sprites = GfxBase->SoftSprites;
    run_gfx_saved.arraywidth = GfxBase->arraywidth;
    run_gfx_saved.default_sprite_width = GfxBase->DefaultSpriteWidth;
    run_gfx_saved.spr_move_disable = GfxBase->SprMoveDisable;
    run_gfx_saved.want_chips = GfxBase->WantChips;
    run_gfx_saved.board_mem_type = GfxBase->BoardMemType;
    run_gfx_saved.bugs = GfxBase->Bugs;
    run_gfx_saved.color_mask = GfxBase->ColorMask;
    run_gfx_saved.monitor_flags = GfxBase->MonitorFlags;
    run_gfx_saved.scan_doubled_sprites = GfxBase->ScanDoubledSprites;
    run_gfx_saved.bp3bits = GfxBase->BP3Bits;
    run_gfx_saved.ext_sprites = GfxBase->ExtSprites;
    run_gfx_saved.gfx_flags = GfxBase->GfxFlags;
    run_gfx_saved.bwshifts = GfxBase->bwshifts;
    run_gfx_saved.strt_fetch_masks = GfxBase->StrtFetchMasks;
    run_gfx_saved.stop_fetch_masks = GfxBase->StopFetchMasks;
    run_gfx_saved.overrun = GfxBase->Overrun;
    run_gfx_saved.real_stops = GfxBase->RealStops;
    run_gfx_saved_valid = 1;
}

static ULONG run_gfx_saved_request(void)
{
    if ((run_gfx_saved.chiprev & SETCHIPREV_AA) == SETCHIPREV_AA)
        return SETCHIPREV_AA;
    if ((run_gfx_saved.chiprev & SETCHIPREV_ECS) == SETCHIPREV_ECS)
        return SETCHIPREV_ECS;
    return SETCHIPREV_A;
}

static void run_gfx_restore_fields(void)
{
    if (!run_gfx_saved_valid) return;
    GfxBase->ChipRevBits0 = run_gfx_saved.chiprev;
    GfxBase->MemType = run_gfx_saved.memtype;
    GfxBase->system_bplcon0 = run_gfx_saved.system_bplcon0;
    GfxBase->SpriteReserved = run_gfx_saved.sprite_reserved;
    GfxBase->SpriteWidth = run_gfx_saved.sprite_width;
    GfxBase->SpriteFMode = run_gfx_saved.sprite_fmode;
    GfxBase->SoftSprites = run_gfx_saved.soft_sprites;
    GfxBase->arraywidth = run_gfx_saved.arraywidth;
    GfxBase->DefaultSpriteWidth = run_gfx_saved.default_sprite_width;
    GfxBase->SprMoveDisable = run_gfx_saved.spr_move_disable;
    GfxBase->WantChips = run_gfx_saved.want_chips;
    GfxBase->BoardMemType = run_gfx_saved.board_mem_type;
    GfxBase->Bugs = run_gfx_saved.bugs;
    GfxBase->ColorMask = run_gfx_saved.color_mask;
    GfxBase->MonitorFlags = run_gfx_saved.monitor_flags;
    GfxBase->ScanDoubledSprites = run_gfx_saved.scan_doubled_sprites;
    GfxBase->BP3Bits = run_gfx_saved.bp3bits;
    GfxBase->ExtSprites = run_gfx_saved.ext_sprites;
    GfxBase->GfxFlags = run_gfx_saved.gfx_flags;
    GfxBase->bwshifts = run_gfx_saved.bwshifts;
    GfxBase->StrtFetchMasks = run_gfx_saved.strt_fetch_masks;
    GfxBase->StopFetchMasks = run_gfx_saved.stop_fetch_masks;
    GfxBase->Overrun = run_gfx_saved.overrun;
    GfxBase->RealStops = run_gfx_saved.real_stops;
}

static void run_gfx_report_mode(const char *tag)
{
    const ULONG mode = PAL_MONITOR_ID | HIRES_KEY;
    struct DimensionInfo dims;
    ULONG unavailable = ModeNotAvailable(mode);
    LONG have_dims;
    memset(&dims, 0, sizeof dims);
    have_dims = GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof dims, DTAG_DIMS, mode);
    Printf("agaboot: RUN - %s: ChipRev=$%02lx MemType=%ld PAL-HIRES unavailable=$%08lx MaxDepth=%ld\n",
           (ULONG)tag, (ULONG)GfxBase->ChipRevBits0, (LONG)GfxBase->MemType,
           unavailable, have_dims ? (LONG)dims.MaxDepth : -1L);
}

static void run_gfx_enable_aa(void)
{
    ULONG got;
    got = SetChipRev(SETCHIPREV_AA);
    /* Some V39 builds derive MemType from the probe; force the documented AA
       bandwidth contract as well.  The whole pre-RUN value is restored below. */
    if ((got & SETCHIPREV_AA) == SETCHIPREV_AA)
        GfxBase->MemType = BANDWIDTH_4X;
    Printf("agaboot: RUN - real SetChipRev(AA) returned $%02lx\n", got);
    run_gfx_report_mode("AA personality active");
}

static void run_gfx_restore_personality(void)
{
    ULONG request, got;
    if (!run_gfx_saved_valid) return;
    request = run_gfx_saved_request();
    /* This runs BEFORE MAGIC_SANDBOX_OFF.  The virtual AGA hardware can satisfy
       A/ECS/AA explicitly, so graphics.library can unwind its V39 display
       personality without probing the RTG desktop after it has reappeared. */
    got = SetChipRev(request);
    Printf("agaboot: RUN - restoring pre-RUN graphics personality request=$%02lx got=$%02lx\n",
           request, got);
    run_gfx_restore_fields();
    run_gfx_report_mode("pre-RUN personality restored");
    run_gfx_saved_valid = 0;
}

/* WHDLoad calls graphics/SetChipRev() for a ReqAGA slave, even when
   ChipRevBits0 already says AGA. Inside the sandbox that call finds the
   emulated Lisa and switches graphics.library into AA mode for real, and
   nothing puts the fucking thing back: SetChipRev(BEST) on the real chips
   afterwards leaves MemType at 3,
   and restoring ChipRevBits0 and MemType by hand does not help either. The
   visible damage: Picasso96's software pointer (SoftSprite=Yes on the
   VideoCore icon) drawn at one fixed spot for good while the real one moves
   invisibly. Only after ReqAGA slaves, never after the OCS slave of the same
   game (phoenix_aga vs phoenix_ocs, 2026-09-13; the probe lines in pointer.c
   found MemType 0 -> 3).
   So while the sandbox is on, SetChipRev is a stub answering with the
   ChipRevBits0 set here: WHDLoad gets its "AGA present" and graphics.library
   is never told. Proven: the pointer survives phoenix_aga with the stub in.
   The stub sits in allocated memory because this program exits; OFF puts the
   vector back and frees it.
       moveq #0,d0 ; move.b ChipRevBits0(a6),d0 ; rts */
static void scr_stub_in(void)
{
    UWORD *code = AllocMem(16, MEMF_PUBLIC);
    char v[16];
    if (!code) return;
    code[0] = 0x7000;
    code[1] = 0x102E; code[2] = (UWORD)((ULONG)&((struct GfxBase *)0)->ChipRevBits0);
    code[3] = 0x4E75;
    CacheClearU();
    APTR old = SetFunction((struct Library *)GfxBase, LVO_SetChipRev, (APTR)code);
    sprintf(v, "%lu", (unsigned long)old);  SetVar((STRPTR)SCR_VAR, v, -1, GVF_GLOBAL_ONLY);
    sprintf(v, "%lu", (unsigned long)code); SetVar((STRPTR)STUB_VAR, v, -1, GVF_GLOBAL_ONLY);
}
static void scr_stub_out(void)
{
    char v[16];
    if (GetVar((STRPTR)SCR_VAR, v, sizeof v, 0) > 0) {
        APTR old = (APTR)strtoul(v, NULL, 10);
        if (old) SetFunction((struct Library *)GfxBase, LVO_SetChipRev, old);
        DeleteVar((STRPTR)SCR_VAR, GVF_GLOBAL_ONLY);
    }
    if (GetVar((STRPTR)STUB_VAR, v, sizeof v, 0) > 0) {
        APTR code = (APTR)strtoul(v, NULL, 10);
        if (code) FreeMem(code, 16);
        DeleteVar((STRPTR)STUB_VAR, GVF_GLOBAL_ONLY);
    }
}

/* ---- the second megabyte on a 1 MB machine -------------------------------
   The game never runs in real chip RAM: the sandbox maps 2 MB of the Pi's
   memory at address 0 whatever the machine has, and the kernel copies in and
   out only as much real chip RAM as there is. What stops a 2 MB game on a
   1 MB machine is Exec's damn memory list - WHDLoad reads it and refuses. So
   while the sandbox is on, Exec gets the range from the real top up to 2 MB
   as a second chip-memory header, at a lower priority than the real one so
   the OS touches it only when the real megabyte is full, and it goes back
   before the mapping does. MaxLocMem follows, since some code reads the chip
   size from there instead of the list. */
#define LEND_NAME "AGA-PISTORM chip"
#define MAXLOC_VAR "AGA_MAXLOCMEM"
extern struct ExecBase *SysBase;
/* Found by what it is, not by its name: AddMemList keeps the NAME POINTER,
   and a string inside this program is gone the moment SANDBOX ON exits - the
   OFF run would be comparing against freed memory. So the name lives in
   allocated public memory and the search goes by range: the one chip header
   starting at or above 512 KB, ending at 2 MB, at priority -10. */
static struct MemHeader *lend_find(void)
{
    for (struct Node *n = SysBase->MemList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        struct MemHeader *mh = (struct MemHeader *)n;
        if ((mh->mh_Attributes & MEMF_CHIP) && (ULONG)mh->mh_Lower >= 0x80000 &&
            (ULONG)mh->mh_Upper == 0x200000 && n->ln_Pri == -10) return mh;
    }
    return NULL;
}
/* The after-game diagnostics - counter dump, pointer probe, chip RAM lending
   notes - go to AGA-diag.log only when ENV:AGA_DIAGLOG is 1: someone who
   just plays needs none of it and waits for it on every F10. A test machine
   sets `SetEnv SAVE AGA_DIAGLOG 1`. */
int aga_diaglog(void)
{
    char v[4];
    return GetVar((STRPTR)"AGA_DIAGLOG", (STRPTR)v, sizeof v, 0) > 0 && v[0] == '1';
}

/* One fixed place for the diagnostics, whatever volumes a machine has */
#define DIAG_LOG  "C:AGA-diag.log"
#define DIAG_PROF "C:AGA-prof.bin"
static void lend_log(const char *line);
/* A game that hangs never reaches the exit that writes AGA-diag.log, and the
   soft reset that gets out takes the counters away - except the kernel keeps
   that session across the reset. agaboot MENU runs at every boot, so it
   appends the kept session here: the hang logs itself. Only with the
   AGA-PISTORM kernel (the diagnostics magic), only when a session was kept,
   and only if it ran frames - a plain desktop reset adds nothing. */
static void log_kept_session(void)
{
    UWORD a, b, kept, hi, lo;
    if (!aga_diaglog()) return;
    Disable();
    DIAG_SEL_W = 0x200;  a = DIAG_DAT_W; b = DIAG_DAT_W;     /* "AGAD" magic */
    DIAG_SEL_W = 0x1600; kept = DIAG_DAT_W;                  /* a session was kept */
    DIAG_SEL_W = 0x1601;                                     /* read the kept one */
    DIAG_SEL_W = 0;      hi = DIAG_DAT_W; lo = DIAG_DAT_W;   /* its frame count */
    DIAG_SEL_W = 0x1602;
    Enable();
    if (a != 0xA6A1 || b != 0xD1A6 || kept != 1 || (hi == 0 && lo == 0)) return;
    lend_log("=== the session before the last soft reset (it did not exit) ===\n");
    Execute((STRPTR)"C:agastat PREV >>" DIAG_LOG, 0, 0);
    Execute((STRPTR)"C:agastat PREV TRACE >>" DIAG_LOG, 0, 0);
    Execute((STRPTR)"C:agastat PREVPROF " DIAG_PROF, 0, 0);
}

static void lend_log(const char *line)
{
    if (!aga_diaglog()) return;
    BPTR f = Open((STRPTR)DIAG_LOG, MODE_READWRITE);
    if (!f) return;
    Seek(f, 0, OFFSET_END);
    Write(f, (APTR)line, strlen(line));
    Close(f);
}
static void chip_lend(int on)
{
    char v[16];
    if (on) {
        if (lend_find()) return;
        ULONG top = 0;
        Forbid();
        for (struct Node *n = SysBase->MemList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
            struct MemHeader *mh = (struct MemHeader *)n;
            if ((mh->mh_Attributes & MEMF_CHIP) && (ULONG)mh->mh_Upper > top) top = (ULONG)mh->mh_Upper;
        }
        Permit();
        if (top == 0 || top >= 0x200000) return;          /* a 2 MB machine: nothing to lend */
        sprintf(v, "%lu", (unsigned long)SysBase->MaxLocMem);
        SetVar((STRPTR)MAXLOC_VAR, v, -1, GVF_GLOBAL_ONLY);
        char *name = AllocMem(32, MEMF_PUBLIC | MEMF_CLEAR);    /* outlives this program; freed at OFF */
        if (name) strcpy(name, LEND_NAME);
        AddMemList(0x200000 - top, MEMF_CHIP | MEMF_PUBLIC | MEMF_LOCAL | MEMF_24BITDMA, -10,
                   (APTR)top, (STRPTR)name);
        SysBase->MaxLocMem = 0x200000;
        { char l[120];
          sprintf(l, "AGALEND on: %lu KB above $%06lx, chip avail now %lu KB\n",
                  (unsigned long)((0x200000 - top) >> 10), (unsigned long)top,
                  (unsigned long)(AvailMem(MEMF_CHIP) >> 10));
          lend_log(l); PutStr(l); }
    } else {
        struct MemHeader *mh = lend_find();
        if (!mh) { lend_log("AGALEND off: nothing lent\n"); return; }
        ULONG size = (ULONG)mh->mh_Upper - (ULONG)mh->mh_Lower;
        char *name = (char *)mh->mh_Node.ln_Name;
        int waited = 0;
        /* WHDLoad gives everything back before its cleanup script runs, but
           give a late FreeMem a moment before pulling the damn floor away. */
        while (mh->mh_Free + sizeof(struct MemHeader) < size && waited < 25) { Delay(10); waited++; }
        if (mh->mh_Free + sizeof(struct MemHeader) < size)
            Printf("agaboot: WARNING %ld bytes of the lent chip RAM still in use, unlinking anyway\n",
                   (long)(size - mh->mh_Free));
        Forbid();
        Remove((struct Node *)mh);
        Permit();
        if (name) FreeMem(name, 32);
        { char l[140];
          sprintf(l, "AGALEND off: %lu KB unlinked, %lu bytes were still in use, chip avail now %lu KB\n",
                  (unsigned long)(size >> 10), (unsigned long)(size - mh->mh_Free),
                  (unsigned long)(AvailMem(MEMF_CHIP) >> 10));
          lend_log(l); PutStr(l); }
        if (GetVar((STRPTR)MAXLOC_VAR, v, sizeof v, 0) > 0) {
            SysBase->MaxLocMem = strtoul(v, NULL, 10);
            DeleteVar((STRPTR)MAXLOC_VAR, GVF_GLOBAL_ONLY);
        }
    }
}

/* What to send at sandbox entry: the preference, or the game if it is AUTO. */
static int ecs_for_this_game(void)
{
    int pref = ecs_pref();
    return (pref < 0) ? game_is_ecs() : pref;
}

static int sandbox(const char *what)
{
    if (!stricmp(what, "?")) {
        char v[16];
        int on = GetVar((STRPTR)CHIPREV_VAR, v, sizeof v, 0) > 0;
        Printf("sandbox %s (chipset reports %s), AGA for games: %s, emulated: %s\n",
               (ULONG)(on ? "ON" : "OFF"), (ULONG)(aga_active() ? "AGA" : "ECS"),
               (ULONG)(armed() ? "ARMED" : "off"),
               (ULONG)(ecs_pref() < 0 ? "per game" : ecs_pref() ? "ECS Denise" : "AGA"));
        return on ? 5 : 0;
    }
    if (!stricmp(what, "AUTO")) {
        /* what the WHDLoad hook calls. Never fails: WHDLoad aborts the whole
           damn game on a non-zero return from ExecuteStartup, and "not armed"
           is a normal state, not an error. */
        if (!armed()) return 0;
        /* Game mode silences the CIA-B interrupt sources AmigaOS leaves
           running, at the moment WHDLoad takes the machine. Left alone they
           hold the CIA's /INT line asserted and the 68k drowns in level 6.
           Kept switchable so the old behaviour is one SetEnv away:
             SetEnv AGA_GAMEMODE 0   change nothing at takeover
             SetEnv AGA_GAMEMODE 1   silence them (the default) */
        {
            char v[16];
            int gm = 1;
            if (GetVar((STRPTR)GAMEMODE_VAR, v, sizeof v, 0) > 0 && v[0] == '0') gm = 0;
            enter_magic = gm ? MAGIC_SANDBOX_GAME : MAGIC_SANDBOX_ON;
        }
        /* which game: its own picture, if it has one, and RTG Image's
           "Settings for" offers it afterwards */
        if (game_key(entry_game, sizeof entry_game))
            SetVar((STRPTR)LASTGAME_VAR, (STRPTR)entry_game, -1, GVF_GLOBAL_ONLY);
        return sandbox("ON");
    }
    if (stricmp(what, "ON") && stricmp(what, "OFF")) return 5;
    int on = !stricmp(what, "ON");
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!GfxBase) return 20;
    if (on) {
        if (aga_active()) { PutStr("agaboot: AGA chipset already active, nothing to do\n"); CloseLibrary((struct Library *)GfxBase); return 0; }
        /* Paula DMAs from chip RAM only, so the emulated mix has to be staged
           there - and in sandbox mode AmigaOS owns every last damn byte. So
           allocate the ring properly and tell Emu68 where it is, instead of
           letting the ARM side write to an address it assumed was free. It
           was not: the first guess landed on the exception vectors, the
           second on memory WHDLoad PRELOAD had just handed the game. If this
           fails, Emu68 plays no audio - it will not fall back to a fixed
           address. */
        {
            APTR ring = AllocMem(RING_BYTES, MEMF_CHIP | MEMF_PUBLIC | MEMF_CLEAR);
            if (ring) {
                char v[16];
                sprintf(v, "%lu", (unsigned long)ring);
                SetVar((STRPTR)RING_VAR, v, -1, GVF_GLOBAL_ONLY);
                AGA_RING = (ULONG)ring;
            } else {
                PutStr("agaboot: no chip RAM for the audio ring, continuing without sound\n");
            }
        }
        /* HAM6 on the RGB port (Chipset menu - RGB port): the same arrangement
           as the ring, 162 KB of it (rgbport.c) */
        rgbport_entry();
        struct aga_picture pic;
        picture_for_entry(&pic);
        CacheClearU();   /* flush the 68k's caches HERE, in this program's own context - not from inside Emu68's abort handler */
        Disable();
        /* Which chipset this game gets, BEFORE the enter word: entering
           resets the virtual chipset, and the core carries the mode across
           that reset on purpose. Ignored by a stock Emu68, like the rest. */
        AGA_CTRL = (UWORD)(0x5E00 | (ecs_for_this_game() ? 1 : 0));
        picture_words(&pic);
        AGA_CTRL = enter_magic;
        Enable();
        if (!aga_active()) {
            /* NOT an error - on purpose. It runs from S:WHDLoad-Startup, and
               WHDLoad aborts the entire game on any non-zero return from
               ExecuteStartup. A missing sandbox is a no-op - the game just
               runs in ECS as it always did - so failing here breaks WHDLoad
               for no benefit. Only genuine faults return non-zero. */
            free_ring();
            rgbport_leave();
            PutStr("agaboot: sandbox not available (stock Emu68, or aga.nosandbox);"
                   " continuing in ECS\n");
            CloseLibrary((struct Library *)GfxBase);
            return 0;   /* see note above: must not fail */
        }
        chip_lend(1);
        if (aga_diaglog()) ptr_probe("entry-before-poke");
        char v[16];
        sprintf(v, "%lu", (unsigned long)GfxBase->ChipRevBits0);
        SetVar((STRPTR)CHIPREV_VAR, v, -1, GVF_GLOBAL_ONLY);
        /* PROGRAM/RUN is different from WHDLoad: Intuition needs V39's real
           AA display personality, not only an AGA-looking public byte.  Call
           the real SetChipRev(AA) BEFORE touching ChipRevBits0 ourselves so
           graphics.library cannot short-circuit the activation.  WHDLoad
           keeps the proven manual-bit + stub path. */
        if (enter_magic == MAGIC_SANDBOX_PROGRAM) {
            run_gfx_snapshot();
            run_gfx_enable_aa();
        } else {
            /* the full set, HR_AGNUS and HR_DENISE included: WHDLoad tests for
               SETCHIPREV_AA, and with only GFXF_AA answered it refuses the slave. */
            GfxBase->ChipRevBits0 |= SETCHIPREV_AA;
        }
        scr_stub_in();
        display_on(GfxBase);
        PutStr("agaboot: sandbox ON, virtual AGA chipset active\n");
    } else {
        int run_display_restore = run_gfx_saved_valid;
        char v[16];
        chip_lend(0);
        scr_stub_out();
        /* RUN only: unwind V39 AA display personality while virtual AGA still
           owns the custom registers, before the real desktop becomes visible.
           Keep a one-shot flag because run_gfx_restore_personality() clears
           run_gfx_saved_valid before the physical-chipset handback below. */
        run_gfx_restore_personality();
        if (GetVar((STRPTR)CHIPREV_VAR, v, sizeof v, 0) > 0) {
            GfxBase->ChipRevBits0 = (UBYTE)atoi(v);
            DeleteVar((STRPTR)CHIPREV_VAR, GVF_GLOBAL_ONLY);
        }
        CacheClearU();   /* dirty lines reach chip_va through the redirect before the leave copies it back */
        Disable();
        AGA_CTRL = MAGIC_SANDBOX_OFF;
        Enable();
        free_ring();     /* after MAGIC_SANDBOX_OFF: the ARM has dropped its pointer */
        rgbport_leave(); /* likewise: core 1 stopped and the real copper was off before chip RAM went back */
        /* Put the OS back on the REAL chipset.  WHDLoad keeps the proven
           lightweight display_on() path.  PROGRAM/RUN is different: an
           ordinary Intuition child may have opened an AA screen (for example
           640x256x8), which leaves the Intuition View/Copper lists built under
           that temporary graphics personality.  Merely pointing COP1LC at
           GfxBase->copinit restores DMA but not the Workbench View; a hires
           4-plane Workbench can therefore come back garbled.

           RemakeDisplay() is Intuition's full-display reconstruction: it
           remakes every Screen/ViewPort and then performs the merge/LoadView.
           Do this only for RUN, after AA personality restoration and after the
           real chipset/HAM handback.  Then ensure the normal DMA channels are
           enabled without overwriting the View's freshly installed COP1LC. */
        if (!aga_active()) {
            if (run_display_restore) {
                IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
                if (IntuitionBase) {
                    RemakeDisplay();
                    Disable();
                    CUSTOM.dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE;
                    Enable();
                    WaitTOF();
                    WaitTOF();
                    PutStr("agaboot: RUN - real Workbench display rebuilt by Intuition\n");
                    CloseLibrary((struct Library *)IntuitionBase);
                    IntuitionBase = NULL;
                } else {
                    display_on(GfxBase);
                    PutStr("agaboot: RUN - Intuition unavailable; used direct display restore\n");
                }
            } else {
                display_on(GfxBase);
            }
        }
        if (aga_diaglog()) ptr_probe("exit-after-restore");
        /* Pi counters after every game, appended to C:AGA-diag.log. The fault
           being chased - no mouse pointer after an AGA game - is the one
           that makes reading counters by hand a pain in the ass: opening a
           Shell without a pointer is the problem. Appending lets an ECS run
           and an AGA run be compared side by side, and only AGA games do it.
           A few KB per game; delete the file to reset it. Never RAM:, the
           point is to survive a power cycle. */
        if (aga_diaglog())
            Execute((STRPTR)"C:agastat >>" DIAG_LOG, 0, 0);
        PutStr(aga_active() ? "agaboot: sandbox still active?\n" : "agaboot: sandbox OFF, real chipset active\n");
    }
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}

/* ---- installer support (setup.c does the text edits) ------------------------
 *
 *   agaboot CHECK [partition:]      pre-flight for the Installer script: sets
 *                                   ENV:AGAPISTORM_CLASSIC / _PS16 / _PI4 /
 *                                   _WRITABLE / _CONFIG / _CONFIG16 to 1, 0 or
 *                                   ? and prints what it found. A partition
 *                                   (the one the user picked when none was
 *                                   found) is taken if config.txt is on it
 *   agaboot INSTALL HOOKS           blocks for S:WHDLoad-Startup,
 *                                   S:WHDLoad-Cleanup and S:User-Startup
 *   agaboot INSTALL CONFIG [PS16] [file]   config.txt boots the AGA kernels:
 *                                   both boards' sections are set, PS16 says
 *                                   this one is a PiStorm16 - its section
 *                                   must exist (default EMU68:config.txt)
 *   agaboot UNINSTALL HOOKS|CONFIG [file]|MENU   undo each of those (CONFIG
 *                                   puts back both boards' kernel lines)
 *
 * Every edit backs the file up to <name>.pre-aga the first time and is safe to
 * repeat: running the installer twice changes nothing the second time. */
extern const char *const setup_whd_on, *const setup_whd_off, *const setup_user_startup;
char *setup_script_set(const char *text, const char *block, int where);
char *setup_script_remove(const char *text);
char *setup_config(const char *text, int install, unsigned opts, int *err);
int setup_has_section(const char *text, int ps16);
char *setup_read(const char *path);
int setup_write(const char *path, const char *text);
int setup_backup(const char *path, const char *text);
void setup_board(int ps16);
const char *setup_section(void);

#include <dos/dostags.h>
#include <dos/dosextens.h>
#define SETUP_OK    "  %-24s %s\n"

static int exists_quiet(const char *path)
{
    BPTR l = Lock((STRPTR)path, ACCESS_READ);
    if (l) UnLock(l);
    return l != 0;
}

/* The Emu68 boot partition as "<volume>:", or "" if none is mounted.
 *
 * On CaffeineOS it is EMU68:, but that is only the FAT partition's LABEL - a
 * card labelled BOOT or NO NAME mounts under that name instead. So look for
 * what makes it the boot partition: config.txt and the Pi firmware.
 * CaffeineOS also keeps its kernels in a kernel directory, and a volume with
 * one wins. A card set up by hand keeps its kernel in the root, and demanding
 * the directory too told such a user (AmigaOS 3.2.3, 2026-09-30) that the
 * partition they were staring at did not exist. It did. Every mounted volume
 * is asked, not the first 16; only mounted ones, so no "insert volume"
 * requester can appear - requesters are off anyway. */
static char boot_vol[40];
static const char *find_boot(void)
{
    if (boot_vol[0]) return boot_vol;
    /* The names are copied out first: nothing may be looked up on a volume
       while the DOS list is locked. Two passes under the one lock, so the
       count cannot change in between. */
    struct DosList *head = LockDosList(LDF_VOLUMES | LDF_READ), *dl;
    int n = 0;
    for (dl = head; (dl = NextDosEntry(dl, LDF_VOLUMES)); ) n++;
    char (*names)[32] = n ? malloc((size_t)n * sizeof *names) : NULL;
    int got = 0;
    for (dl = head; names && got < n && (dl = NextDosEntry(dl, LDF_VOLUMES)); got++) {
        UBYTE *b = (UBYTE *)BADDR(dl->dol_Name);
        int len = b[0] < 30 ? b[0] : 30;
        memcpy(names[got], b + 1, len);
        names[got][len] = ':';
        names[got][len + 1] = 0;
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR win = me->pr_WindowPtr;
    me->pr_WindowPtr = (APTR)-1;
    int pick = -1;                     /* the first boot partition found */
    for (int i = 0; i < got; i++) {
        char p[64];
        snprintf(p, sizeof p, "%sconfig.txt", names[i]);
        if (!exists_quiet(p)) continue;
        snprintf(p, sizeof p, "%sstart4.elf", names[i]);
        int fw = exists_quiet(p);
        if (!fw) {
            snprintf(p, sizeof p, "%sstart.elf", names[i]);
            fw = exists_quiet(p);
        }
        if (!fw) continue;
        snprintf(p, sizeof p, "%skernel", names[i]);
        if (exists_quiet(p)) { pick = i; break; }   /* CaffeineOS's: take it */
        if (pick < 0) pick = i;
    }
    if (pick >= 0) strcpy(boot_vol, names[pick]);
    me->pr_WindowPtr = win;
    free(names);
    return boot_vol;
}

/* The partition the user picked in the Installer's requester because
 * find_boot() found none. A pick only has to prove one thing: config.txt is
 * on it. It must be a partition itself ("Emu68:"), not a drawer on one - the
 * Pi reads config.txt from the root, so a copy in a drawer does nothing.
 * Kept in boot_vol, so config_txt() and the rest use it too. */
static const char *pick_boot(const char *path)
{
    size_t n = strlen(path);
    boot_vol[0] = 0;
    if (n < 2 || n > sizeof boot_vol - 1 || path[n - 1] != ':') return boot_vol;
    char p[64];
    snprintf(p, sizeof p, "%sconfig.txt", path);
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR win = me->pr_WindowPtr;
    me->pr_WindowPtr = (APTR)-1;
    if (exists_quiet(p)) strcpy(boot_vol, path);
    me->pr_WindowPtr = win;
    return boot_vol;
}

static const char *config_txt(void)
{
    static char p[64];
    snprintf(p, sizeof p, "%sconfig.txt", find_boot()[0] ? find_boot() : "EMU68:");
    return p;
}

static int edit_script(const char *path, const char *block, int where, int install)
{
    char *t = setup_read(path);
    if (!t) { Printf(SETUP_OK, (ULONG)path, (ULONG)"CANNOT READ"); return 10; }
    char *n = install ? setup_script_set(t, block, where) : setup_script_remove(t);
    int rc = 0;
    if (!n) Printf(SETUP_OK, (ULONG)path, (ULONG)(install ? "already set up" : "nothing to remove"));
    else {
        if (install && !setup_backup(path, t)) { Printf(SETUP_OK, (ULONG)path, (ULONG)"CANNOT BACK UP - left alone"); rc = 10; }
        else if (!setup_write(path, n))        { Printf(SETUP_OK, (ULONG)path, (ULONG)"CANNOT WRITE"); rc = 10; }
        else Printf(SETUP_OK, (ULONG)path, (ULONG)(install ? "set up" : "restored"));
        free(n);
    }
    free(t);
    return rc;
}

static int edit_config(const char *path, int install, unsigned opts, int ps16)
{
    char *t = setup_read(path);
    if (!t) { Printf(SETUP_OK, (ULONG)path, (ULONG)"CANNOT READ"); return 10; }
    int err, rc = 0;
    setup_board(ps16);
    char *n = setup_config(t, install, opts, &err);
    if (err == 1) {
        Printf("  %-24s has no %s section - not a config this understands, left alone\n", (ULONG)path,
               (ULONG)(install ? setup_section() : "[gpio17=0] or [gpio24=1]"));
        rc = 10;
    } else if (!n) Printf(SETUP_OK, (ULONG)path, (ULONG)(install ? "already boots the AGA kernel" : "nothing to restore"));
    else {
        if (install && !setup_backup(path, t)) { Printf(SETUP_OK, (ULONG)path, (ULONG)"CANNOT BACK UP - left alone"); rc = 10; }
        else if (!setup_write(path, n))        { Printf(SETUP_OK, (ULONG)path, (ULONG)"CANNOT WRITE (read-only?)"); rc = 10; }
        else Printf(SETUP_OK, (ULONG)path, (ULONG)(install ? "boots the AGA kernel now" : "boots the previous kernel again"));
        free(n);
    }
    free(t);
    return rc;
}

/* Run a command and keep the first line it prints (empty on failure). */
static void run_capture(const char *cmd, char *line, int size)
{
    line[0] = 0;
    BPTR out = Open((STRPTR)"T:agaboot.tmp", MODE_NEWFILE);
    if (!out) return;
    LONG r = SystemTags((STRPTR)cmd, SYS_Output, out, SYS_Input, 0, TAG_END);
    Close(out);
    if (r == 0) {
        BPTR f = Open((STRPTR)"T:agaboot.tmp", MODE_OLDFILE);
        if (f) {
            LONG n = Read(f, line, size - 1);
            Close(f);
            line[n > 0 ? n : 0] = 0;
            char *nl = strpbrk(line, "\r\n");
            if (nl) *nl = 0;
        }
    }
    DeleteFile((STRPTR)"T:agaboot.tmp");
}

static void set_flag(const char *name, int v)     /* 1, 0, or -1 = "?" (could not tell) */
{
    SetVar((STRPTR)name, (STRPTR)(v < 0 ? "?" : v ? "1" : "0"), -1, GVF_GLOBAL_ONLY);
}

#include <graphics/text.h>

/* Chipset menu - About. A window, not a requester, because a requester has
   one damn font: the credit line goes in the screen's own font, bold, and
   the licence lines below it in topaz 8. Closes on its close gadget, a click
   inside or any key. */
static int about(void)
{
    static const char *const head[] = {
        "AGA-PISTORM " AGA_PISTORM_VERSION,
        "made by Astair86 for the Amiga community",
        frf_run_deferred_id,
    };
    static const char *const body[] = {
        "An AGA chipset (Alice, Lisa and Paula) emulated on the Raspberry",
        "Pi, for WHDLoad games on the classic PiStorm and the PiStorm16.",
        "",
        "AGA-PISTORM and its Amiga tools are free software under the GNU",
        "General Public License, version 2 (Licenses/GPL-2.0.txt). The",
        "chipset contains code from UAE and WinUAE by Bernd Schmidt,",
        "Alessandro Bissacco, Toni Wilen and others (GPL).",
        "",
        "The kernel is Emu68 by Michal Schulz, Mozilla Public License 2.0",
        "(Licenses/MPL-2.0.txt), with the AGA-PISTORM chipset built in;",
        "as a whole it is distributed under the GPL version 2, as the",
        "MPL 2.0 allows. VideoCore.card is from Emu68-tools by Michal",
        "Schulz, MPL 2.0, with changes by Astair86. AGA-PISTORM's source",
        "is in Source/ in the package; the Emu68 source is next to it.",
        "",
        "Thanks to the Emu68, PiStorm and CaffeineOS projects, and to",
        "Future Retro Fusion for the RGB port size and RUN ideas.",
        "",
        "Special thank you to katzazakis, FraBro, AngelClaww and",
        "Future Retro Fusion!",
        "",
        "This program comes with ABSOLUTELY NO WARRANTY.",
        "Use it at your own risk - back up your SD card first.",
    };
    enum { NH = sizeof head / sizeof head[0], NB = sizeof body / sizeof body[0], MARGIN = 16 };
    int rc = 20;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    struct Screen *scr = NULL;
    struct DrawInfo *dri = NULL;
    struct TextFont *big = NULL, *small = NULL;
    struct Window *win = NULL;
    if (!IntuitionBase || !GfxBase) goto out;
    scr = LockPubScreen(NULL);
    if (!scr) goto out;
    dri = GetScreenDrawInfo(scr);
    big = OpenFont(scr->Font);
    static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };
    small = OpenFont(&topaz8);
    if (!dri || !big || !small) goto out;

    /* measure with a scratch RastPort, then size the window to the text */
    struct RastPort mrp;
    InitRastPort(&mrp);
    int w = 0;
    SetFont(&mrp, big);
    SetSoftStyle(&mrp, FSF_BOLD, AskSoftStyle(&mrp));
    for (int i = 0; i < NH; i++) { int t = TextLength(&mrp, (STRPTR)head[i], strlen(head[i])); if (t > w) w = t; }
    SetFont(&mrp, small);
    SetSoftStyle(&mrp, 0, AskSoftStyle(&mrp));
    for (int i = 0; i < NB; i++) { int t = TextLength(&mrp, (STRPTR)body[i], strlen(body[i])); if (t > w) w = t; }
    int bh = big->tf_YSize + 2, sh = small->tf_YSize + 2;
    int iw = w + 2 * MARGIN;
    int ih = MARGIN + NH * bh + small->tf_YSize + NB * sh + MARGIN;

    win = OpenWindowTags(NULL,
        WA_PubScreen, (ULONG)scr,
        WA_Title, (ULONG)"About AGA-PISTORM",
        WA_InnerWidth, iw, WA_InnerHeight, ih,
        WA_Left, scr->Width > iw ? (scr->Width - iw) / 2 : 0,
        WA_Top, scr->Height > ih ? (scr->Height - ih) / 2 : 0,
        WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
        WA_Activate, TRUE, WA_RMBTrap, TRUE, WA_AutoAdjust, TRUE,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY | IDCMP_MOUSEBUTTONS,
        TAG_DONE);
    if (!win) goto out;

    struct RastPort *rp = win->RPort;
    int x0 = win->BorderLeft + MARGIN, y = win->BorderTop + MARGIN;
    SetDrMd(rp, JAM1);
    SetFont(rp, big);
    SetSoftStyle(rp, FSF_BOLD, AskSoftStyle(rp));
    for (int i = 0; i < NH; i++) {
        SetAPen(rp, dri->dri_Pens[i == 0 ? HIGHLIGHTTEXTPEN : TEXTPEN]);
        int t = TextLength(rp, (STRPTR)head[i], strlen(head[i]));
        Move(rp, win->BorderLeft + (iw - t) / 2, y + big->tf_Baseline);
        Text(rp, (STRPTR)head[i], strlen(head[i]));
        y += bh;
    }
    y += small->tf_YSize;
    SetFont(rp, small);
    SetSoftStyle(rp, 0, AskSoftStyle(rp));
    SetAPen(rp, dri->dri_Pens[TEXTPEN]);
    for (int i = 0; i < NB; i++) {
        Move(rp, x0, y + small->tf_Baseline);
        Text(rp, (STRPTR)body[i], strlen(body[i]));
        y += sh;
    }

    for (int done = 0; !done; ) {
        WaitPort(win->UserPort);
        struct IntuiMessage *m;
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            if (m->Class == IDCMP_CLOSEWINDOW || m->Class == IDCMP_VANILLAKEY ||
                (m->Class == IDCMP_MOUSEBUTTONS && m->Code == SELECTUP)) done = 1;
            ReplyMsg((struct Message *)m);
        }
    }
    rc = 0;
out:
    if (win) CloseWindow(win);
    if (small) CloseFont(small);
    if (big) CloseFont(big);
    if (dri) FreeScreenDrawInfo(scr, dri);
    if (scr) UnlockPubScreen(NULL, scr);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    GfxBase = NULL; IntuitionBase = NULL;
    return rc;
}

/* Which Pi the running AGA-PISTORM kernel was built for and which it runs on:
   3 or 4 each, or both 0 when the kernel does not say (an older one, or not
   this one - then the reads land on the real chipset and are ignored). */
void kernel_boards(int *built, int *runs)   /* also picture.c's */
{
    static const UWORD sel[2] = { D_BUILD_BOARD, D_RUN_BOARD };
    ULONG v[2];
    for (int i = 0; i < 2; i++) {
        Disable();
        DIAG_SEL_W = sel[i];
        ULONG hi = DIAG_DAT_W;
        ULONG lo = DIAG_DAT_W;
        Enable();
        v[i] = (hi << 16) | lo;
    }
    *built = (v[0] == 3 || v[0] == 4) ? (int)v[0] : 0;
    *runs  = (v[1] == 3 || v[1] == 4) ? (int)v[1] : 0;
    if (!*built || !*runs) *built = *runs = 0;
}

static int check(const char *pick)
{
    char variant[64], board[96];
    run_capture("C:Emu68Info VARIANT", variant, sizeof variant);
    run_capture("C:Emu68Info BOARDNAME", board, sizeof board);
    /* No C:Emu68Info means "cannot tell", not "no": the Installer asks instead.
       Emu68 1.1 names the board at runtime - "pistorm" (classic), "pistorm16",
       "pistorm32lite". 1.0.x only had the build name, "pistorm" or
       "pistorm32lite", and a PiStorm16 kernel of that age may say the latter:
       so "pistorm32lite" is "cannot tell" too, and the Installer asks. */
    int classic = !variant[0] ? -1 : !strcmp(variant, "pistorm");
    int ps16 = (!variant[0] || !strcmp(variant, "pistorm32lite")) ? -1 : !strcmp(variant, "pistorm16");
    int pi4 = !board[0] ? -1 : strstr(board, "Pi 4") || strstr(board, "Pi 400") || strstr(board, "Compute Module 4");
    /* the Pi 3 has its own kernel since 1.1; the Installer picks it by this.
       The Zero 2 W is the same SoC family - VideoCore IV, the 19.2 MHz timer
       the kernel tells the two generations apart by - so it takes the Pi 3
       kernel too (untested: nobody here has one). */
    int pi3 = !board[0] ? -1 : strstr(board, "Pi 3") || strstr(board, "Compute Module 3") || strstr(board, "Zero 2");
    /* The real Agnus, read before any sandbox: VPOSR bit 12 is its NTSC bit on
       OCS and ECS alike. Pre-answers the Installer's PAL/NTSC question. */
    int ntsc = aga_active() ? -1 : (*(volatile UWORD *)0xDFF004 & 0x1000) != 0;
    const char *boot = pick && pick[0] ? pick_boot(pick) : find_boot();
    int writable = 0;
    if (boot[0]) {
        char probe[64];
        snprintf(probe, sizeof probe, "%sagaboot.write-test", boot);
        BPTR f = Open((STRPTR)probe, MODE_NEWFILE);
        if (f) { Close(f); DeleteFile((STRPTR)probe); writable = 1; }
    }
    /* the Installer copies the kernel and overlays here */
    SetVar((STRPTR)"AGAPISTORM_BOOT", (STRPTR)boot, -1, GVF_GLOBAL_ONLY);
    int config = 0, config16 = 0, unicam = 0, palovl = 0;
    char *t = boot[0] ? setup_read(config_txt()) : NULL;
    int have_cfg = t != NULL;
    if (t) {
        config = setup_has_section(t, 0);      /* each board's section, whichever this is */
        config16 = setup_has_section(t, 1);
        /* Overlays already in config.txt settle their question: the installer
           only ever adds lines. dtoverlay=pal also explains a "PAL" Agnus on
           an NTSC machine - Emu68 writes the PAL bit into BEAMCON0 at boot
           and masks the NTSC bit out of VPOSR (aarch64/vectors.c). */
        for (char *p = t; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
            while (*p == ' ' || *p == '\t') p++;
            if (!strncmp(p, "dtoverlay=unicam", 16)) unicam = 1;
            if (!strncmp(p, "dtoverlay=pal", 13) && (p[13] == '\r' || p[13] == '\n' || p[13] == ',' || !p[13])) palovl = 1;
        }
        free(t);
    }
    /* 2 MB of chip RAM, as the OS counted it at boot. The game itself runs in
       the emulated 2 MB, but entry and exit copy 2 MB between the real chip RAM
       and the emulated one - on a 1 MB machine the upper half is a mirror of
       the lower, and the copy back would put stale data over the OS. And
       WHDLoad refuses a 2 MB game when the OS reports 1 MB anyway. */
    ULONG chip = AvailMem(MEMF_CHIP | MEMF_TOTAL);
    int chip2m = chip >= 0x1C0000;
    set_flag("AGAPISTORM_CLASSIC", classic);
    set_flag("AGAPISTORM_PS16", ps16);
    set_flag("AGAPISTORM_PI4", pi4);
    set_flag("AGAPISTORM_PI3", pi3);
    set_flag("AGAPISTORM_WRITABLE", writable);
    set_flag("AGAPISTORM_CONFIG", config);
    set_flag("AGAPISTORM_CONFIG16", config16);
    set_flag("AGAPISTORM_CHIP2M", chip2m);
    set_flag("AGAPISTORM_NTSC", ntsc);
    set_flag("AGAPISTORM_UNICAM", unicam);
    set_flag("AGAPISTORM_PALOVL", palovl);
    Printf("  PiStorm variant          %s\n", (ULONG)(variant[0] ? variant : "unknown (no C:Emu68Info?)"));
    Printf("  Raspberry Pi             %s\n", (ULONG)(board[0] ? board : "unknown"));
    {
        int kb, kr;
        kernel_boards(&kb, &kr);
        if (kb)
            Printf("  AGA-PISTORM kernel       for a Pi %ld, running on a Pi %ld%s\n", (ULONG)kb, (ULONG)kr,
                   (ULONG)(kb != kr ? " - run the installer again" : ""));
    }
    Printf("  Agnus                    %s\n", (ULONG)(ntsc < 0 ? "unknown (AGA active)" : ntsc ? "NTSC" : "PAL"));
    Printf("  Framethrower in config   %s\n", (ULONG)(unicam ? "yes" : "no"));
    Printf("  dtoverlay=pal in config  %s\n", (ULONG)(palovl ? "yes (the system already runs as PAL)" : "no"));
    Printf("  Chip RAM                 %ld KB%s\n", chip >> 10, (ULONG)(chip2m ? "" : " (games get 2 MB from the Pi)"));
    Printf("  Emu68 boot partition     %s %s\n", (ULONG)(boot[0] ? boot : "NOT FOUND"),
           (ULONG)(!boot[0] ? "" : writable ? "(writable)" : "(READ-ONLY)"));
    if (!have_cfg)
        PutStr("  config.txt               missing\n");
    else {
        Printf("  config.txt [gpio17=0]    %s\n", (ULONG)(config ? "found (classic PiStorm)" : "not found"));
        Printf("  config.txt [gpio24=1]    %s\n", (ULONG)(config16 ? "found (PiStorm16)" : "not found"));
    }
    /* the answer is in the ENV flags; a non-zero return would only give the
       Installer script an error to trip over */
    return 0;
}

/* BUSTEST [HAM6]: how fast the kernel moves data through the real bus - the
   number that decides whether an AGA picture can be drawn into real chip RAM
   every damn frame for the Amiga's own RGB port (a 320 x 256 HAM6 frame is
   61,440 bytes). 64 KB of chip RAM is lent to the kernel ($DFF1EC) for four timed
   runs ($596N; the kernel's aga_bustest_run). With HAM6 a 320 x 256 HAM6
   screen is in front meanwhile, so the real Agnus fetches six bitplanes while
   the kernel writes, as it would with the picture up. */
#define D_BUSTEST 470                              /* mode, bytes, us, worst ns: arm/aga_diag.c pins them */
#define AGA_BUSBUF (*(volatile ULONG *)0xDFF1EC)
static ULONG diag_read(UWORD sel)
{
    if (sel >= 0x100) sel = 0x1700 + (sel - 0x100); /* counters from 256 up: $100 is the log */
    Disable();
    DIAG_SEL_W = sel;
    ULONG hi = DIAG_DAT_W;
    ULONG lo = DIAG_DAT_W;
    Enable();
    return (hi << 16) | lo;
}


/* FRF_RUN_RTG_ASL_BRIDGE_V0_9 ----------------------------------------------
 * RUN starts from an RTG/P96 Workbench on the user's machine.  Some native
 * applications (RedPill is the motivating case) open an ASL ScreenMode
 * requester before they bring a PAL/AGA screen to the front, and may later
 * open another RTG custom screen.  Do not tear down the virtual AGA sandbox
 * for those transitions.  Only arbitrate HDMI ownership:
 *
 *   frontmost Intuition screen is RTG -> P96 owns HDMI
 *   frontmost Intuition screen native -> virtual AGA owns HDMI
 *
 * The RGB-port HAM6 path continues in either state.  This deliberately uses
 * no fake custom-register identity probes and no diagnostic counters.
 */
static volatile int program_rtg_mon_stop;
static volatile int program_rtg_mon_state;       /* 0 dead, 1 launching, 2 running */
static volatile int program_rtg_mon_sent_yield;
static int program_rtg_own_intui, program_rtg_own_gfx;

static int program_modeid_is_rtg(ULONG id)
{
    if (id == INVALID_ID) return 0;
    switch (id & MONITOR_ID_MASK) {
        case DEFAULT_MONITOR_ID:
#ifdef NTSC_MONITOR_ID
        case NTSC_MONITOR_ID:
#endif
#ifdef PAL_MONITOR_ID
        case PAL_MONITOR_ID:
#endif
#ifdef VGA_MONITOR_ID
        case VGA_MONITOR_ID:
#endif
#ifdef A2024_MONITOR_ID
        case A2024_MONITOR_ID:
#endif
#ifdef PROTO_MONITOR_ID
        case PROTO_MONITOR_ID:
#endif
#ifdef EURO72_MONITOR_ID
        case EURO72_MONITOR_ID:
#endif
#ifdef EURO36_MONITOR_ID
        case EURO36_MONITOR_ID:
#endif
#ifdef SUPER72_MONITOR_ID
        case SUPER72_MONITOR_ID:
#endif
#ifdef DBLNTSC_MONITOR_ID
        case DBLNTSC_MONITOR_ID:
#endif
#ifdef DBLPAL_MONITOR_ID
        case DBLPAL_MONITOR_ID:
#endif
            return 0;
    }
    return 1;
}

static void program_front_screen_snapshot(struct Screen **sp, ULONG *modep)
{
    struct Screen *sc = NULL;
    ULONG mode = INVALID_ID;
    ULONG lock = LockIBase(0);
    if (IntuitionBase) {
        /* FirstScreen is the frontmost Intuition screen.  Using ActiveWindow
         * here is wrong for ASL: a requester can change display ownership
         * before the active-window pointer has settled. */
        sc = IntuitionBase->FirstScreen;
        if (sc && GfxBase) mode = GetVPModeID(&sc->ViewPort);
    }
    UnlockIBase(lock);
    if (sp) *sp = sc;
    if (modep) *modep = mode;
}

static void program_rtg_set_owner(int want_yield)
{
    want_yield = !!want_yield;
    if (want_yield == program_rtg_mon_sent_yield) return;
    Disable();
    AGA_CTRL = want_yield ? MAGIC_PROGRAM_RTG_YIELD : MAGIC_PROGRAM_RTG_RESUME;
    Enable();
    program_rtg_mon_sent_yield = want_yield;
}

static LONG program_rtg_monitor(void)
{
    program_rtg_mon_state = 2;
    while (!program_rtg_mon_stop) {
        struct Screen *sc;
        ULONG mode;
        program_front_screen_snapshot(&sc, &mode);
        program_rtg_set_owner(sc && program_modeid_is_rtg(mode));
        Delay(1);      /* one PAL tick; kernel also gives a new external HVS list 3-frame grace */
    }
    program_rtg_set_owner(0);
    program_rtg_mon_state = 0;
    return 0;
}

static int program_rtg_monitor_start(void)
{
    program_rtg_own_intui = program_rtg_own_gfx = 0;
    if (!IntuitionBase) {
        IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
        program_rtg_own_intui = IntuitionBase != NULL;
    }
    if (!GfxBase) {
        GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
        program_rtg_own_gfx = GfxBase != NULL;
    }
    if (!IntuitionBase || !GfxBase) goto fail;

    /* Critical difference from the abandoned V0.3 monitor: yield the already
     * frontmost RTG Workbench synchronously BEFORE the child is launched. */
    {
        struct Screen *sc;
        ULONG mode;
        program_front_screen_snapshot(&sc, &mode);
        program_rtg_mon_sent_yield = 0;
        if (sc && program_modeid_is_rtg(mode)) {
            Disable(); AGA_CTRL = MAGIC_PROGRAM_RTG_YIELD; Enable();
            program_rtg_mon_sent_yield = 1;
            PutStr("agaboot: RUN - RTG/ASL guard: existing P96 screen retains HDMI\n");
        }
    }

    program_rtg_mon_stop = 0;
    program_rtg_mon_state = 1;
    {
        struct TagItem tags[] = {
            { NP_Entry,     (ULONG)program_rtg_monitor },
            { NP_Name,      (ULONG)"agaboot RUN RTG-ASL guard" },
            { NP_StackSize, 8192 },
            { NP_Priority,  0 },
            { TAG_DONE,     0 }
        };
        if (!CreateNewProcTagList(tags)) {
            program_rtg_mon_state = 0;
            program_rtg_set_owner(0);
            goto fail;
        }
    }
    return 1;

fail:
    if (program_rtg_own_gfx && GfxBase) { CloseLibrary((struct Library *)GfxBase); GfxBase = NULL; }
    if (program_rtg_own_intui && IntuitionBase) { CloseLibrary((struct Library *)IntuitionBase); IntuitionBase = NULL; }
    program_rtg_own_intui = program_rtg_own_gfx = 0;
    return 0;
}

static void program_rtg_monitor_stop_now(void)
{
    program_rtg_mon_stop = 1;
    for (int i = 0; i < 100 && program_rtg_mon_state; ++i) Delay(1);
    /* Fail safe: never leave the kernel in yielded state after the child. */
    Disable(); AGA_CTRL = MAGIC_PROGRAM_RTG_RESUME; Enable();
    program_rtg_mon_sent_yield = 0;

    /* If the helper somehow failed to exit, leak the two library opens rather
     * than close bases under a still-running Process. */
    if (!program_rtg_mon_state) {
        if (program_rtg_own_gfx && GfxBase) { CloseLibrary((struct Library *)GfxBase); GfxBase = NULL; }
        if (program_rtg_own_intui && IntuitionBase) { CloseLibrary((struct Library *)IntuitionBase); IntuitionBase = NULL; }
        program_rtg_own_intui = program_rtg_own_gfx = 0;
    }
}
static int bustest(int ham6)
{
    static const char *const what[4] = { "16-bit writes, bus lock each", "32-bit writes, bus lock each",
                                         "16-bit writes, lock per 64 words", "16-bit reads, bus lock each" };
    int built, runs, rc = 0;
    kernel_boards(&built, &runs);
    if (!built) { PutStr("agaboot: not the AGA-PISTORM kernel\n"); return 5; }
    if (aga_active()) { PutStr("agaboot: not while the sandbox is up\n"); return 5; }
    APTR buf = AllocMem(65536 + 16, MEMF_CHIP | MEMF_CLEAR);
    if (!buf) { PutStr("agaboot: no 64 KB of chip RAM free\n"); return 10; }
    struct Screen *scr = NULL;
    if (ham6) {
        IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
        if (IntuitionBase)
            scr = OpenScreenTags(NULL, SA_DisplayID, PAL_MONITOR_ID | HAM_KEY, SA_Width, 320, SA_Height, 256,
                                 SA_Depth, 6, SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, TAG_DONE);
        if (!scr) PutStr("agaboot: no HAM6 screen - measuring without one\n");
        else Delay(10);                            /* let it come up */
    }
    ULONG a = ((ULONG)buf + 3) & ~3UL;
    Disable(); AGA_BUSBUF = a; Enable();
    Printf("agaboot: real bus test, 64 KB of chip RAM at $%08lx%s\n", a, (ULONG)(scr ? ", HAM6 screen up" : ""));
    for (int m = 0; m < 4; m++) {
        Disable(); AGA_CTRL = (UWORD)(0x5960 | m); Enable();
        ULONG mode = diag_read(D_BUSTEST), bytes = diag_read(D_BUSTEST + 1);
        ULONG us = diag_read(D_BUSTEST + 2), worst = diag_read(D_BUSTEST + 3);
        if (mode != (ULONG)m || !us || !bytes) { Printf("  %-34s no answer (a kernel without BUSTEST?)\n", (ULONG)what[m]); rc = 5; continue; }
        ULONG bpms = bytes * 1000 / us;            /* bytes per millisecond */
        ULONG kbs = bpms * 1000 / 1024;
        ULONG fps10 = bpms * 10000 / 61440;        /* HAM6 frames a second, x10 */
        Printf("  %-34s %6ld us  %5ld KB/s  %3ld.%ld HAM6 frames/s  slowest %ld ns\n",
               (ULONG)what[m], us, kbs, fps10 / 10, fps10 % 10, worst);
    }
    Disable(); AGA_BUSBUF = 0; Enable();
    if (scr) CloseScreen(scr);
    if (IntuitionBase) { CloseLibrary((struct Library *)IntuitionBase); IntuitionBase = NULL; }
    FreeMem(buf, 65536 + 16);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && !stricmp(argv[1], "BUSTEST")) return bustest(argc >= 3 && !stricmp(argv[2], "HAM6"));
    if (argc >= 2 && !stricmp(argv[1], "CHECK")) return check(argc >= 3 ? argv[2] : NULL);
    if (argc >= 2 && !stricmp(argv[1], "ABOUT")) return about();
    if (argc >= 3 && (!stricmp(argv[1], "INSTALL") || !stricmp(argv[1], "UNINSTALL"))) {
        int install = !stricmp(argv[1], "INSTALL");
        if (!stricmp(argv[2], "HOOKS")) {
            int rc = 0;
            rc |= edit_script("S:WHDLoad-Startup", setup_whd_on, 1, install);   /* first: see setup.c */
            rc |= edit_script("S:WHDLoad-Cleanup", setup_whd_off, 1, install);
            rc |= edit_script("S:User-Startup", setup_user_startup, 0, install);
            return rc ? 10 : 0;
        }
        if (!stricmp(argv[2], "CONFIG")) {
            /* INSTALL CONFIG [FT] [PAL] [PS16] [file]: FT = a Framethrower
               (unicam), PAL = an NTSC Agnus that should run the system as PAL,
               PS16 = a PiStorm16 (its own section and kernel) */
            const char *path = config_txt();
            unsigned opts = 0;
            int ps16 = 0;
            for (int i = 3; i < argc; i++) {
                if (!stricmp(argv[i], "FT")) opts |= 1;
                else if (!stricmp(argv[i], "PAL")) opts |= 2;
                else if (!stricmp(argv[i], "PS16")) ps16 = 1;
                else path = argv[i];
            }
            return edit_config(path, install, opts, ps16);
        }
        if (!install && !stricmp(argv[2], "MENU")) {
            if (file_exists(MENU_FILE)) write_menu(MENU_FILE, 1);
            if (file_exists(DOPUS_MENU))
                dopus_menu_update(DOPUS_MENU, "Chipset", NULL, NULL, NULL, NULL, NULL, 0);
            PutStr("  Chipset menu             removed (gone after the next reboot)\n");
            return 0;
        }
        PutStr("usage: agaboot INSTALL HOOKS|CONFIG [FT] [PAL] [PS16] [file] | UNINSTALL HOOKS|CONFIG [file]|MENU\n");
        return 5;
    }
    /* AUDMASK 0-15: which of the four emulated Paula channels reach the mix.
       Diagnostic - isolate one channel on a running game to hear it alone. */
    if (argc >= 3 && !stricmp(argv[1], "AUDMASK")) {
        LONG m = atol((const char *)argv[2]);
        if (m < 0 || m > 15) { PutStr("agaboot: AUDMASK takes 0-15\n"); return 5; }
        Disable(); AGA_CTRL = (UWORD)(0x5D00 | (m & 15)); Enable();
        Printf("agaboot: audio mask now %ld (bit n = channel n)\n", m);
        return 0;
    }
    if (argc >= 3 && !stricmp(argv[1], "SANDBOX")) {
        /* SANDBOX OFF <0-4>: bisect the leave. Each level runs one more step of
           aga_sandbox_leave and then returns, so a level that kills the machine
           names the step that did it. Settable at runtime on purpose - as a
           cmdline option this needed a boot, and therefore a card out of the
           Amiga and into the PC, for every rung. Fuck that. */
        if (argc >= 4 && !stricmp(argv[2], "OFF")) {
            int lvl = atoi(argv[3]);
            if (lvl >= 0 && lvl <= 4) {
                Disable();
                AGA_CTRL = (UWORD)(0x5B00 | lvl);
                Enable();
                Printf("agaboot: leave bisect level %ld\n", (long)lvl);
            }
        }
        /* SANDBOX ON <picture words>: size, look, X= Y= for this entry */
        if (argc >= 4 && !stricmp(argv[2], "ON")) zoom_req = args_from(argc, argv, 3);
        return sandbox(argv[2]);
    }
    if (argc >= 3 && !stricmp(argv[1], "BEAM")) {
        /* BEAM NORMAL|EXACT|INTERP: how far the raster position a program
           reads may run ahead of the line the chipset core has drawn - one
           pacing step (NORMAL, the default), not at all, or up to a frame
           (1.102). Holds until the next reboot. */
        int m = !stricmp(argv[2], "EXACT") ? 1 : !stricmp(argv[2], "INTERP") ? 2
              : !stricmp(argv[2], "NORMAL") ? 0 : -1;
        static const char *const bn[3] = { "NORMAL", "EXACT", "INTERP (1.102)" };
        if (m < 0) { PutStr("agaboot: BEAM NORMAL, EXACT or INTERP\n"); return 5; }
        Disable(); AGA_CTRL = (UWORD)(0x5810 | m); Enable();
        Printf("agaboot: beam %s\n", (ULONG)bn[m]);
        return 0;
    }
    if (argc >= 3 && !stricmp(argv[1], "CODEDIRECT")) {
        /* CODEDIRECT ON|OFF: from the next game, code in chip RAM is read
           where it lives (ON, the default) or through Emu68's software cache
           as before 1.107 (OFF). An A/B switch; holds until the next reboot. */
        int on = !stricmp(argv[2], "ON") ? 1 : !stricmp(argv[2], "OFF") ? 0 : -1;
        if (on < 0) { PutStr("agaboot: CODEDIRECT ON or OFF\n"); return 5; }
        Disable(); AGA_CTRL = (UWORD)(0x5940 | on); Enable();
        Printf("agaboot: chip RAM code %s, from the next game\n",
               (ULONG)(on ? "read where it lives" : "read through the software cache"));
        return 0;
    }
    if (argc >= 3 && !stricmp(argv[1], "BLITTIMING")) {
        /* BLITTIMING REAL|FAST|NOHOLD|FASTNOHOLD: blits report finished after
           their real duration or a fixed 9 us (FAST, 1.101); NOHOLD raises
           every completion at once even while the last BLIT is unanswered
           (1.102). Holds until the next reboot. */
        static const char *const names[4] = { "REAL", "FAST", "NOHOLD", "FASTNOHOLD" };
        int m = -1;
        for (int i = 0; i < 4; i++) if (!stricmp(argv[2], names[i])) m = i;
        if (m < 0) { PutStr("agaboot: BLITTIMING REAL, FAST, NOHOLD or FASTNOHOLD\n"); return 5; }
        Disable(); AGA_CTRL = (UWORD)(0x5800 | m); Enable();
        Printf("agaboot: blit timing %s\n", (ULONG)names[m]);
        return 0;
    }
    if (argc >= 3 && !stricmp(argv[1], "ZOOM") && !stricmp(argv[2], "ASK"))
        return picture_window();             /* Chipset menu - RTG Image (picture.c) */
    if (argc >= 3 && !stricmp(argv[1], "ZOOM")) {
        /* ZOOM [FULL|720x272|640x256] [SHARP|SMOOTH|TV] [4:3|INTEGER|FILL]
           [SCANLINES=0-4] [LACED=0-4] [FLICKERFIX=ON|OFF] [BRIGHTNESS=0-4]
           [BORDER=0-10] [BORDERX=] [BORDERY=] [PAL|NTSC] [X=n] [Y=n]: change
           the full-screen picture now, and for every game until the next
           reboot. The words not given keep what ENV:AGA_ZOOM says.
           GAME=<drawer> first: that game's own picture instead, saved (it
           starts from all games' when it has none); GAME=<drawer> alone
           shows it, GAME=<drawer> REMOVE gives the game all games' again. */
        static struct aga_picture pic;       /* static: off main's frame (picture.c) */
        static char v[PICTURE_TEXT];
        if (!strnicmp(argv[2], "GAME=", 5)) {
            const char *key = argv[2] + 5;
            if (!key[0]) { PutStr("agaboot: ZOOM GAME=<the game's drawer> [words|REMOVE]\n"); return 5; }
            if (argc >= 4 && !stricmp(argv[3], "REMOVE")) {
                picture_forget_game(key);
                Printf("agaboot: %s gets the all-games picture again\n", (ULONG)key);
                return 0;
            }
            picture_load(&pic, 0);
            int own = picture_load_game(&pic, key);
            if (argc == 3) {
                picture_format(&pic, v);
                Printf("agaboot: %s: %s%s\n", (ULONG)key, (ULONG)v, (ULONG)(own ? "" : " (all games')"));
                return 0;
            }
            if (!picture_parse(args_from(argc, argv, 3), &pic)) {
                PutStr("agaboot: ZOOM GAME=<drawer> and picture words - see ZOOM\n");
                return 5;
            }
            if (!picture_store_game(&pic, key, 1)) {
                Printf("agaboot: could not keep %s's picture\n", (ULONG)key);
                return 10;
            }
            picture_format(&pic, v);
            Printf("agaboot: %s: %s, saved\n", (ULONG)key, (ULONG)v);
            return 0;
        }
        picture_load(&pic, 0);
        if (!picture_parse(args_from(argc, argv, 2), &pic)) {
            PutStr("agaboot: ZOOM FULL|720x272|640x256 SHARP|SMOOTH|TV 4:3|INTEGER|FILL SCANLINES=0-4\n"
                   "         LACED=0-4 FLICKERFIX=ON|OFF BRIGHTNESS=0-4 BORDER=0-10 PAL|NTSC X=n Y=n\n"
                   "         (any of them); GAME=<drawer> ... for one game\n");
            return 5;
        }
        picture_send(&pic);
        picture_border_desktop(pic.bx, pic.by);     /* the TV border: the desktop's too */
        /* and for the games started after it: every entry sets the picture
           again from AGA_ZOOM, so without this a ZOOM typed on the desktop
           was undone by the very next game. Not saved - SetEnv SAVE, or RTG
           Image's Save, does that. */
        picture_store(&pic, 0);
        picture_format(&pic, v);
        Printf("agaboot: picture %s\n", (ULONG)v);
        return 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "POSITION")) {
        /* RTG Image's Position... straight from a Shell: saved when kept */
        static struct aga_picture pic;
        static char v[PICTURE_TEXT];
        picture_load(&pic, 0);
        if (!picture_position(&pic)) { PutStr("agaboot: position left alone\n"); return 0; }
        picture_store(&pic, 1);
        picture_format(&pic, v);
        Printf("agaboot: picture %s, saved\n", (ULONG)v);
        return 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "PROBE")) return ptr_probe(argc >= 3 ? argv[2] : "manual");
    if (argc >= 3 && !stricmp(argv[1], "REDIRECT")) {
        /* REDIRECT 0|1|2: chip RAM through Emu68's abort handler with the real
           chipset left running (1 = top 64 KB, 2 = all of it, 0 = off). The
           mechanism sandbox entry relies on, tested on its own. */
        int n = atoi(argv[2]);
        if (n < 0 || n > 2) return 5;
        CacheClearU();
        Disable();
        AGA_CTRL = (UWORD)(0x5C00 | n);
        Enable();
        Printf("agaboot: chip RAM redirect %s\n",
               (ULONG)(n == 0 ? "OFF (window copied back)" : n == 1 ? "ON for the top 64 KB" : "ON for ALL chip RAM"));
        return 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "AGAGAMES")) {
        /* AGAGAMES ON|OFF for scripts; no argument, or ASK, opens a requester
           (the menu entry uses ASK on purpose). Putting the state in the menu
           LABEL does not work: the label is written into the menu file, and
           ToolsDaemon and Dopus only read that file at startup. A label saying
           "- Active" kept claiming the switch was on for the rest of the
           session after it had been turned off - the tool was right, the menu
           was fucking lying. A requester reads the state when it opens, so it
           cannot go stale, and it gives the confirmation a menu click
           otherwise never showed. */
        if (argc >= 3 && !stricmp(argv[2], "ON"))  arm_set(1);
        else if (argc >= 3 && !stricmp(argv[2], "OFF")) arm_set(0);
        else if (argc < 3 || !stricmp(argv[2], "ASK")) {
            /* One item for the whole Chipset menu. Picking a mode also turns
               the emulation on, because that is plainly what picking one
               means - nobody chooses a chipset for games that are about to
               run on the real one. "Always AGA" is not here on purpose:
               Automatic already gives every AGA game AGA, so a fourth button
               would earn its space about once a year. It is still one
               `agaboot ECSGAMES OFF` away in a Shell. */
            {   /* The kernel on the card was installed for the other Pi: say so
                   before anything else. A Pi 3 kernel on a Pi 4 works as a Pi 4
                   one; a Pi 4 kernel on a Pi 3 runs games without the picture. */
                int kb, kr;
                kernel_boards(&kb, &kr);
                if (kb && kb != kr) {
                    struct EasyStruct ws = { sizeof(struct EasyStruct), 0, (UBYTE *)"AGA-PISTORM",
                        (UBYTE *)(kb == 3 ? "This AGA-PISTORM kernel was installed\n"
                                            "for a Raspberry Pi 3, but the PiStorm\n"
                                            "has a Pi 4 now.\n\n"
                                            "Games still run. Run the AGA-PISTORM\n"
                                            "installer again for the Pi 4 kernel."
                                          : "This AGA-PISTORM kernel was installed\n"
                                            "for a Raspberry Pi 4, but the PiStorm\n"
                                            "has a Pi 3 now.\n\n"
                                            "Games run without the AGA picture.\n"
                                            "Run the AGA-PISTORM installer again\n"
                                            "for the Pi 3 kernel."),
                        (UBYTE *)"OK" };
                    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
                    if (IntuitionBase) {
                        EasyRequestArgs(NULL, &ws, NULL, NULL);
                        CloseLibrary((struct Library *)IntuitionBase);
                    }
                }
            }
            int on = armed();
            int pref = ecs_pref();
            struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"AGA-PISTORM",
                                     (UBYTE *)(!on ? "WHDLoad games run on the REAL chipset.\n\n"
                                                     "Automatic gives each game the chipset its\n"
                                                     "WHDLoad slave asks for. ECS forces an ECS\n"
                                                     "Denise on every game."
                                               : pref < 0 ? "Games run on the emulated chipset,\n"
                                                     "AUTOMATIC: each one gets the chipset its\n"
                                                     "WHDLoad slave asks for.\n\n"
                                                     "Pick ECS only for a game that still\n"
                                                     "looks dark."
                                               : pref ? "Games run on the emulated chipset,\n"
                                                     "forced to ECS DENISE.\n\n"
                                                     "AGA games look wrong like this - go back\n"
                                                     "to Automatic for them."
                                               : "Games run on the emulated chipset,\n"
                                                     "forced to AGA.\n\n"
                                                     "Some ECS games come out very dark."),
                                     (UBYTE *)(on ? "Automatic|ECS mode|Turn off|Cancel"
                                                  : "Automatic|ECS mode|Leave off") };
            IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
            if (!IntuitionBase) return 20;
            int r = EasyRequestArgs(NULL, &es, NULL, NULL);
            CloseLibrary((struct Library *)IntuitionBase);
            if (r == 1)      { ecs_pref_set(-1); arm_set(1); }
            else if (r == 2) { ecs_pref_set(1);  arm_set(1); }
            else if (r == 3 && on) arm_set(0);
        }
        {
            int pref = ecs_pref();
            Printf("agaboot: AGA for WHDLoad games is %s, chipset %s\n",
                   (ULONG)(armed() ? "ON" : "OFF"),
                   (ULONG)(pref < 0 ? "per game" : pref ? "forced to ECS" : "forced to AGA"));
        }
        return 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "ECSGAMES")) {
        /* Which chipset the emulation presents. Same requester-not-label
           reasoning as AGAGAMES above. Takes effect on the NEXT game: the
           word is sent at sandbox entry, so a game already running keeps
           the chipset it started with. */
        if (argc >= 3 && !stricmp(argv[2], "ON"))  ecs_pref_set(1);
        else if (argc >= 3 && !stricmp(argv[2], "OFF")) ecs_pref_set(0);
        else if (argc >= 3 && !stricmp(argv[2], "AUTO")) ecs_pref_set(-1);
        else if (argc >= 3 && !stricmp(argv[2], "?")) {
            /* What AUTO would decide for the CURRENT directory. Run it inside a
               game's drawer to see what that game will get, without launching
               it - the only way to check the slave reading on a real install. */
            int pref = ecs_pref();
            Printf("agaboot: setting %s; this directory reads as %s\n",
                   (ULONG)(pref < 0 ? "AUTO (per game)" : pref ? "always ECS" : "always AGA"),
                   (ULONG)(game_is_ecs() ? "ECS/OCS" : "AGA, or no slave to judge by"));
            return 0;
        }
        else if (argc < 3 || !stricmp(argv[2], "ASK")) {
            int pref = ecs_pref();
            struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"AGA-PISTORM",
                                     (UBYTE *)(pref < 0
                                       ? "Each game gets the chipset its WHDLoad\n"
                                         "slave asks for. This is the normal\n"
                                         "setting.\n\n"
                                         "Override it only if a game looks wrong."
                                       : pref
                                       ? "Every game runs on an ECS DENISE.\n\n"
                                         "ECS games get their full palette,\n"
                                         "but AGA games look wrong."
                                       : "Every game runs on the AGA chipset.\n\n"
                                         "Some ECS games come out very dark."),
                                     (UBYTE *)"Automatic|Always ECS|Always AGA" };
            IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
            if (!IntuitionBase) return 20;
            int r = EasyRequestArgs(NULL, &es, NULL, NULL);
            CloseLibrary((struct Library *)IntuitionBase);
            if (r == 1) ecs_pref_set(-1);
            else if (r == 2) ecs_pref_set(1);
            else ecs_pref_set(0);
        }
        {
            int pref = ecs_pref();
            Printf("agaboot: emulated chipset is %s\n",
                   (ULONG)(pref < 0 ? "chosen per game" : pref ? "ECS Denise" : "AGA"));
        }
        return 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "RGBPORT")) {
        /* RGBPORT ASK: the RGB port window (Chipset menu - RGB port).
           RGBPORT POSITION: its calibration frame straight from a Shell.
           RGBPORT HAM6|ONLY|OFF [X=n] [Y=n]: the game's picture on the
           Amiga's own RGB port as HAM6 - next to HDMI (HAM6), or with HDMI
           black (ONLY) - moved right / down by X lores pixels and Y lines.
           Off by default; saved in ENVARC:AGA_RGBPORT, used from the next game. */
        struct rgb_port rp;
        char v[48];
        if (argc < 3 || !stricmp(argv[2], "ASK")) return rgbport_window();
        rgbport_load(&rp);
        if (!stricmp(argv[2], "POSITION")) {
            if (!rgbport_position(&rp)) { PutStr("agaboot: RGB port position left alone\n"); return 0; }
        } else if (!rgbport_parse(args_from(argc, argv, 2), &rp)) {
            PutStr("agaboot: RGBPORT HAM6|ONLY|OFF X=n Y=n (any of them), POSITION or ASK\n");
            return 5;
        }
        rgbport_store(&rp, 1);
        rgbport_format(&rp, v);
        Printf("agaboot: RGB port %s, saved\n", (ULONG)v);
        return 0;
    }
    if (argc >= 3 && !stricmp(argv[1], "OVERLAY")) {
        /* OVERLAY ON|IDLE|OFF: the display registers drawn over the AGA picture.
           ON  - over every AGA screen: photograph a game that has no quit,
                 since on a classic PiStorm the reset that ends it reboots the
                 Pi and takes the kernel's own records with it
           IDLE- ON, and also on a blank plane while the sandbox idles (for a
                 game that hangs before it draws; hides WHDLoad's splash menu)
           OFF - neither (the default). Until the next reboot either way. */
        UWORD w = !stricmp(argv[2], "ON") ? 2 : !stricmp(argv[2], "IDLE") ? 3 : 0;
        Disable(); AGA_CTRL = (UWORD)(0x5F00 | w); Enable();
        Printf("agaboot: overlay %s\n", (ULONG)(w == 2 ? "ON" : w == 3 ? "ON, idle plane too" : "OFF"));
        return 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "DISPLAY")) {
        GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
        if (!GfxBase) return 20;
        if (!aga_active()) { PutStr("agaboot: sandbox not active\n"); CloseLibrary((struct Library *)GfxBase); return 5; }
        display_on(GfxBase);
        Printf("agaboot: copper/bitplane/sprite DMA on, COP1LC = copinit $%08lx\n", (ULONG)GfxBase->copinit);
        CloseLibrary((struct Library *)GfxBase);
        return 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "SYSTEMWIDE")) {
        /* The whole machine on the emulated chipset. SANDBOX ON already does
           this; the menu item only puts a warning in front of it, because
           there it is one click and the failure mode is a frozen machine
           with unsaved work on it. No fucking thanks. */
        if (argc < 3 || !stricmp(argv[2], "ASK")) {
            struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"AGA-PISTORM",
                (UBYTE *)"THIS IS UNSTABLE\nit might freeze your machine",
                (UBYTE *)"Turn it on anyway|Cancel" };
            IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
            if (!IntuitionBase) return 20;
            int r = EasyRequestArgs(NULL, &es, NULL, NULL);
            CloseLibrary((struct Library *)IntuitionBase);
            if (r != 1) { PutStr("agaboot: left alone\n"); return 0; }
        }
        enter_magic = MAGIC_SANDBOX_ON;
        zoom_default = 2;                    /* the desktop is a standard screen */
        if (argc >= 3) zoom_req = args_from(argc, argv, 2);   /* SYSTEMWIDE [ASK] [picture words] */
        return sandbox("ON");
    }
    if (argc >= 3 && !stricmp(argv[1], "RUN")) {
        /* RUN <program> [args...]: one ordinary AGA program on the emulated
           chipset - for a program that is not a WHDLoad game (those need
           nothing: the WHDLoad hook does it). The sandbox is entered before
           the program starts, so an AGA-only program finds AGA and opens its
           screen, and left when it ends: System wide for as long as one
           program runs, with System wide's caveat - save your work first.
           Already in the sandbox (System wide), it only runs the program.
           The program's return code is agaboot's. */
        static char cmd[512];
        cmd[0] = 0;
        for (int i = 2; i < argc; i++) {
            const char *a = argv[i];
            int q = !a[0] || strchr(a, ' ') != NULL;
            if (strlen(cmd) + strlen(a) + 4 >= sizeof cmd) { PutStr("agaboot: RUN - the command line is too long\n"); return 10; }
            if (cmd[0]) strcat(cmd, " ");
            if (q) strcat(cmd, "\"");
            strcat(cmd, a);
            if (q) strcat(cmd, "\"");
        }
        int entered = 0;
        if (!aga_active()) {
            /* FRF_AGS2_RUN_DEFERRED_V0_1
             * RUN is still the desktop/OS-style sandbox (CIAs remain available),
             * but it uses a separate entry word so the kernel can postpone
             * physical RGB/HAM6 ownership until the emulated native display
             * has actually completed two frames. Normal SANDBOX ON remains
             * immediate and WHDLoad keeps using GAME mode. */
            enter_magic = MAGIC_SANDBOX_PROGRAM;
            zoom_default = 2;                /* a program's screen is a standard one, like the desktop's */
            sandbox("ON");
            enter_magic = MAGIC_SANDBOX_ON;  /* RUN's special entry is one-shot */
            if (!aga_active()) {
                PutStr("agaboot: RUN - the emulated AGA chipset is not available, so it was not started\n");
                return 10;
            }
            entered = 1;
            PutStr("agaboot: RUN - PROGRAM scope active; RGB/HAM6 takeover deferred to native frames\n");
        }
        Printf("agaboot: running %s on the emulated AGA chipset\n", (ULONG)cmd);
        int rtg_guard = entered ? program_rtg_monitor_start() : 0;
        if (rtg_guard)
            PutStr("agaboot: RUN - automatic RTG/ASL screen ownership guard armed\n");
        else if (entered)
            PutStr("agaboot: RUN - RTG/ASL guard unavailable; continuing with native presentation\n");
        BPTR in = Input(), out = Output(), nil_in = 0, nil_out = 0;
        if (!in) in = nil_in = Open((STRPTR)"NIL:", MODE_OLDFILE);
        if (!out) out = nil_out = Open((STRPTR)"NIL:", MODE_NEWFILE);
        struct TagItem tags[] = { { SYS_Input, (ULONG)in }, { SYS_Output, (ULONG)out },
                                  { SYS_UserShell, TRUE }, { TAG_DONE, 0 } };
        LONG rc = SystemTagList((STRPTR)cmd, tags);   /* synchronous: the handles stay open */
        if (rtg_guard) program_rtg_monitor_stop_now();
        if (nil_in) Close(nil_in);
        if (nil_out) Close(nil_out);
        /* back on the real chipset - unless the program left the sandbox
           itself (a WHDLoad game started this way: its cleanup hook did) */
        if (entered && aga_active()) sandbox("OFF");
        if (rc == -1) { PutStr("agaboot: RUN - could not start it\n"); return 10; }
        return (int)rc;
    }
    if (argc >= 2 && !stricmp(argv[1], "MODE")) {
        int aga = aga_active();
        PutStr(aga ? "AGA\n" : "ECS\n");
        return aga ? 5 : 0;
    }
    if (argc >= 2 && !stricmp(argv[1], "MENU")) {
        int rc = 0;
        log_kept_session();                  /* at boot: a hang logs itself */
        {   /* at boot too: a saved TV border for the RTG desktop, which the
               card forgets at every reboot (the games' is sent as they start) */
            struct aga_picture pic;
            picture_load(&pic, 0);
            if (pic.bx || pic.by) picture_border_desktop(pic.bx, pic.by);
        }
        if (file_exists(MENU_FILE) && !write_menu(MENU_FILE, 0)) {
            Printf("agaboot: cannot write %s\n", (ULONG)MENU_FILE);
            rc = 10;
        }
        if (file_exists(DOPUS_MENU)) {
            if (!file_exists(DOPUS_BAK)) copy_file(DOPUS_MENU, DOPUS_BAK);
            /* About last, under everything else */
            static const char *const extra_items[8] = { PIC_LABEL, PIC_CMD,
                                                        RGB_LABEL, RGB_CMD,
                                                        SYSW_LABEL, SYSW_CMD,
                                                        ABOUT_LABEL, ABOUT_CMD };
            int r = dopus_menu_update(DOPUS_MENU, "Chipset", MENU_LABEL, MENU_CMD,
                                      NULL, NULL, extra_items, 4);
            if (r) { Printf("agaboot: cannot update %s (%ld)\n", (ULONG)DOPUS_MENU, (long)r); rc = 10; }
        }
        return rc;
    }
    if (argc < 2 || (stricmp(argv[1], "AGA") && stricmp(argv[1], "ECS"))) {
        PutStr("usage: agaboot AGA|ECS [ASK] | MODE | MENU | ABOUT\n"
               "       agaboot AGAGAMES ON|OFF|ASK   emulate AGA for WHDLoad games\n"
               "       agaboot SYSTEMWIDE [ASK] [zoom]  the whole machine on the emulated\n"
               "                                     chipset (unstable, not recommended)\n"
               "       agaboot RUN program [args]  one AGA program (not a WHDLoad game) on\n"
               "                                     the emulated chipset until it ends\n"
               "       agaboot ZOOM [FULL|720x272|640x256] [SHARP|SMOOTH|TV] [4:3|INTEGER|FILL]\n"
               "                    [SCANLINES=0-4] [X=n] [Y=n] | ASK\n"
               "                                     the picture: how much of the frame fills\n"
               "                                     the screen, the look, the position\n"
               "                                     (ENV:AGA_ZOOM; ASK = the RTG Image window)\n"
               "       agaboot POSITION           move the picture on a calibration screen\n"
               "       agaboot RGBPORT HAM6|ONLY|OFF [X=n] [Y=n] | POSITION | ASK\n"
               "                                     the game on the RGB port as HAM6, too or\n"
               "                                     instead of HDMI (ONLY), and where\n"
               "       agaboot ECSGAMES AUTO|ON|OFF|ASK  chipset per game, or forced\n"
               "       agaboot SANDBOX ON|OFF|?   ON takes an optional zoom, OFF a bisect level 0-4\n"
               "       agaboot REDIRECT 0|1|2     chip RAM via the abort handler, chipset untouched\n");
        return 5;
    }
    int aga = stricmp(argv[1], "AGA") == 0;
    int with_ask = argc >= 3 && !stricmp(argv[2], "ASK");
    if (with_ask) {
        if (aga_active() == aga) {
            struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"AGA-PISTORM",
                                     (UBYTE *)(aga ? "AGA mode is already active." : "ECS mode is already active."),
                                     (UBYTE *)"OK" };
            IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
            if (IntuitionBase) { EasyRequestArgs(NULL, &es, NULL, NULL); CloseLibrary((struct Library *)IntuitionBase); }
            return 0;
        }
        if (!ask(aga ? "Reboot the PiStorm into AGA mode?\n(one boot; the next reboot returns to ECS)"
                     : "Reboot the PiStorm into ECS mode?"))
            return 0;
    } else {
        PutStr(aga ? "Rebooting into AGA mode (one-shot; a normal reboot returns to ECS)...\n"
                   : "Rebooting into ECS mode...\n");
        Delay(25);
    }
    Disable();
    AGA_CTRL = aga ? MAGIC_AGA : MAGIC_ECS;
    /* still here: the Emu68 build does not support the switch */
    Enable();
    Delay(50);
    PutStr("This Emu68 does not support the AGA/ECS switch (no AGA-PISTORM build?)\n");
    return 10;
}
