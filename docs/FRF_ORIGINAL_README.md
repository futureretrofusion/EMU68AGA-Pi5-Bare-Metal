# AGA-PISTORM

An **unofficial** Emu68 fork: native AGA chipset emulation for PiStorm/Emu68 on an
Amiga 500 — "Amiga on Amiga". Do not report its problems to the Emu68 project.

The Pi already replaces the 68k; this makes it replace Agnus/Alice, Denise/Lisa
and Paula too. A chipset emulator in C runs on a spare ARM core, the emulated
CPU's chip RAM lives in Pi RAM, custom-register accesses are trapped and served
by the emulator, the picture goes out over the Pi's HDMI, and the real A500
chipset is left doing keyboard, mouse/joystick, serial and clock.

## Status

**The chipset core is validated frame by frame against WinUAE.** Frames were
captured from eight AGA games plus a Kickstart boot, a CLI screen and a
purpose-built test program. All match pixel for pixel except a handful whose
differences the evidence blames on the harness, not the core: snapshots are
taken at frame start, so a game's mid-frame CPU writes (double-buffer swaps,
sprite pointers) cannot be reproduced on replay. One 0.05% case is the
immediate blitter not spending cycles a real one spends. See
`docs/VALIDATION-FINDINGS.md`.

**The Pi side runs on hardware (2026-09-08).** On an A500 with a classic
PiStorm and a Pi 4, sandbox mode enters and leaves cleanly with no MMU remap:
chip RAM is served from the ARM-side copy through Emu68's abort handler. AmigaOS
keeps running on the virtual chipset with interrupts, timers, keyboard and
mouse, an OS screen renders through the virtual copper, and Banshee AGA's intro
is drawn by the emulated chipset with sound through the real Paula. See
`docs/HARDWARE-BRINGUP.md`, "The sandbox works", for what was broken and how it
was cornered.

**Release 1.110 (2026-09-30).** WHDLoad AGA games and demos play on the A500 in
the sandbox with picture, music and sound effects, and return to the desktop
with F10 - tested with Worms: The Director's Cut, Banshee, Alien Breed: Tower
Assault, Reshoot Proxima 3, Virtual Karting 1 and 2 and the demos Synergy,
Shiva, Nexus 7 and Starstruck. 1.110 adds picture settings on HDMI: a flicker
fixer that weaves an interlaced screen into one steady picture, scanlines for
it, brightness, a TV border that also shrinks the RTG desktop (a new command in
the AGA-PISTORM VideoCore.card), NTSC games, and a picture of its own for any
game, tested on an A500 with a CM4. 1.109's installer finds the Emu68 boot
partition on a card that CaffeineOS did not set up, and asks for it when it
cannot, and its kernels have a new boot splash. The game can also go out on the
Amiga's own RGB port, as HAM6 drawn by the Pi's second core into borrowed chip
RAM (`arm/aga_rgbout.c`; off by default, Chipset menu -> RGB port); 1.108 added
a choice of its size (384x286 down to 320x256) and a steady 25 fps, and
`agaboot RUN` puts one non-WHDLoad AGA program on the emulated chipset for as
long as it runs - ideas from Future Retro Fusion's
[PiStorm-AGA-HAM6](https://github.com/futureretrofusion/PiStorm-AGA-HAM6). In the FRF
AGS2 RUN-deferred variant, RUN still enters the virtual chipset before the
child starts, but physical RGB/HAM6 ownership waits for two consecutive
completed native-display frames. Normal SANDBOX and WHDLoad entry remain
immediate and `arm/aga_rgbout.c` is unchanged.
1.107 brought the RGB port, RGB2RTG's scale (4:3, integer, fill), scanlines, a
TV look and a Position screen on HDMI, the standard screen's true position,
and Virtual Karting's "hardware chunky" colours. The release notes are in
`package/README.txt`.

## Layout

| path | what |
|---|---|
| `core/` | the chipset emulator: copper, blitter, AGA playfield, sprites, audio, virtual floppy. Portable C11, no dependencies |
| `arm/` | Emu68 glue: register trap, chipset thread, HVS video, Paula audio, the HAM6 copy for the Amiga's RGB port, sandbox switching, plus `emu68-aga.patch` |
| `host/` | `agahost`, which replays a snapshot or draws a test scene, and the unit tests |
| `tools/` | validation harness, the Amiga-side tools and their deployment |
| `dist/` | built artefacts: the Emu68 kernels and the Amiga binaries |
| `docs/` | plan, architecture, Emu68 hook points, hardware bring-up, validation findings |

## Building the host core and tests

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

## Validating against WinUAE

`tools/uaesnap.py` drives `winuae-gdb.exe` (copy it from the vscode-amiga-debug
extension into `tools/winuae-gdb/`), boots a floppy or directory, and captures
frame snapshots: registers, AGA palette, chip RAM, DMA records and a screenshot.

```bash
python tools/uaesnap.py out/snap --launch --adf tools/agatest/agatest.adf --wait 30 --count 8 --every 4
build/agahost -snap out/snap/t1 -out out/t1.png
python tools/compare.py out/t1.png out/snap/t1/screenshot.png -o out/cmp.png
```

Pixels only tell you that something moved. To find out *which cycle*, build the
core with the DMA slot tracer and diff the traced slots against WinUAE's
records:

```bash
cmake -S . -B build-trace -DCMAKE_C_FLAGS=-DAGA_TRACE && cmake --build build-trace
build-trace/agahost -snap out/snap/t1 -out /dev/null -trace ours.agat
python tools/tracecmp.py out/snap/t1 ours.agat
```

Every damn timing bug found so far was located this way, not from the pixels.

## The Amiga side

Small 68k tools, built with amiga-gcc, that make the emulation usable from the
CaffeineOS desktop:

| tool | what |
|---|---|
| `agaboot` | switch the machine between ECS and AGA, report the mode, build the desktop menu, enter and leave sandbox mode, the RTG Image and RGB port settings |
| `agadisk` | boot or insert ADF images on the virtual floppy, fullscreen or windowed |
| `agawindow` | tell the emulator where its window sits on the RTG screen |
| `mousebtn` | inject mouse events, so a remote session can open and screenshot a menu |

`tools/amiga/agactl.py` installs and checks all of it over caffed, CRC-verified:

```bash
python tools/amiga/agactl.py all --port 7334      # tools, Chipset menu, WHDLoad hooks
python tools/amiga/agactl.py status --port 7334   # what the machine is running
```

## Reference emulators

`third_party/` is not tracked. WinUAE is the authority on AGA behaviour. E-UAE is
kept alongside it: it holds the older UAE/WinUAE code that much of the core was
adapted from (see Credits), and it states timing constants plainly in headers
where WinUAE has restructured them into code.

## Credits

- **UAE and WinUAE** (GPL; Bernd Schmidt, Alessandro Bissacco, Toni Wilen and
  the other UAE authors): the chipset core contains their code - some copied,
  more translated into C - and elsewhere follows their way of doing things:
  - blitter: the fill step (copied); normal blits and the line mode
    (translated); the fill table; the cycles per word
  - copper: the classic UAE copper (translated); the WAIT/SKIP compare
  - playfield: the fetch tables, fetch modes, display window, delay offset,
    BSCAN2 modulos and dual playfield split (copied); colour writes, register
    handlers and HAM (translated); UAE's fetch and line model
  - sprites: start/stop and the DMA cycle steps (copied); SPRES and
    VSTART/VSTOP (translated)
  - collisions: the CLXDAT read (copied); the CLXCON masks (translated)
  - custom registers: setclr and a few short lines
  - disk: the DD track length and gap; the DSKBYTR bits
  - audio: four interrupt and timing rules, rewritten; no code copied

  Much of it is the older UAE/WinUAE code as kept in E-UAE (Richard Drummond's
  UAE port), from before WinUAE's 2024-2025 rewrite of custom.cpp and
  drawing.cpp. The timing was checked against WinUAE's DMA records, and WinUAE
  was the reference every frame was compared with. The header of each file in
  `core/src` says what it took, with the copyright lines of the files it came
  from. WinUAE: <https://www.winuae.net>, source
  <https://github.com/tonioni/WinUAE>.
- **PiStorm** by Claude Schwarz (captain-amygdala) and **PiStorm600** by LemaruX -
  the hardware.
- **Emu68** by Michal Schulz, with contributions from CrypticalCode0, MBeijer,
  mras0, rondoval, captain-amygdala, ronaegis, apolkosnik, mdpye and TomCat666 -
  the kernel this is built into (MPL-2.0).
- **WHDLoad** by Wepl - the slaves in `tools/whdslave` are built from his
  kick31.asm.
- Testing: katzazakis, FraBro and Angelclaww.

License: GPL-2.0-only (see LICENSE; the text is in COPYING). The changes
`arm/emu68-aga.patch` makes to Emu68's own files are MPL-2.0, like the files
they change (MPL-2.0.txt), and so are the VideoCore.card changes in
`package/videocore-src`. The kernel as a whole - Emu68 with the chipset built
in - is distributed under the GPL-2.0, as MPL-2.0 section 3.3 allows; its
third-party notices are generated into the release's
`Licenses/Emu68-third-party-notices.txt` by `tools/mkpackage.py`, which also
makes the Emu68 source tarball published next to each release.
