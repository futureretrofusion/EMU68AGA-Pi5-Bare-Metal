# Pi5 standalone Amiga development fork

Local-only experimental port of FRF Emu68AGA to BCM2712/RP1.

- Portable AGA 1.119 chipset: `core/` (copied from local release archive).
- PiStorm/Emu68 legacy hardware glue: `arm/` (**reference only**).
- Independent Pi5 HAL capability guard: `pi5/include`, `pi5/src`.
- First-stage ARM64 debug UART boot candidate: `pi5/boot`.
- Portable core host and ARM64 compilation tests: `pi5/coretest`.

Run:

```sh
make -C pi5 test
make -C pi5/boot check
make -C pi5/coretest test
make -C pi5/coretest arm64
```

These checks do **not** prove physical boot. The first-stage binary
`pi5/boot/build/frf-pi5-diag.img` is diagnostic-only and uses the Pi5's
3-pin PL011 debug port; it is not an Emu68 kernel.

Do not write to Amiga/Pi3 SD media or publish a release until the
Pi5 hardware bring-up and full regression suite are complete.

## Separate Pi 5 hardware test image (v0.3)

Pi5-only source: `pi5/hwtest/`. Build with:
```sh
make -C pi5/hwtest check
make -C pi5/hwtest -f Makefile.test test
python3 pi5/hwtest/stage_package.py
```
The generated `pi5/hwtest/build/FRF_PI5_EL1_MMU_HARDWARE_TEST_v0.3.zip`
contains a **Pi5-only** little-endian EL1 MMU / UART / ARM64 JIT-alias
diagnostic, an earlier serial-only fallback and debugging symbols.
Read `pi5/hwtest/README.md` before using **a separate test card**.

The available host/QEMU checks pass, but actual physical Pi5 boot, BE8
Emu68 integration, 68K-to-AArch64 JIT execution on Pi5, SD, USB, HDMI
and Amiga chipset runtime remain unverified. Neither this test nor its
packager writes to boot media or touches Pi3/Pi4 development.


## HDMI hardware candidate v0.4 (November 2026)

Pi5-only source: pi5/hwtest/display.c and display.h, with mailbox framebuffer
and framebuffer page mappings in the same hardware test. 16/32bpp host
raster rendering and framebuffer page table construction pass QEMU user tests.
This is a best-effort firmware framebuffer output, not a Pi5 KMS driver.

    make -C pi5/hwtest check
    make -C pi5/hwtest -f Makefile.screen test
    make -C pi5/hwtest -f Makefile.test test
    python3 pi5/hwtest/stage_package.py

Image: pi5/hwtest/build/frf-pi5-hdmi.img
ZIP:   pi5/hwtest/build/FRF_PI5_HDMI_HARDWARE_TEST_v0.4.zip

Pi3/Pi4 sources and cards remain untouched. No physical Pi5 HDMI test,
no Kickstart loader or complete 68K Amiga runtime is claimed.


### v0.5 HDMI stage-debug after physical feedback

The first Pi5 hardware test of v0.4 drew only a partial title.
Pi5-only v0.5 builds frf-pi5-stage.img, with HDMI-first checkpoint
0-9 in the title, cache-published drawing and optional UART fallback.
See pi5/hwtest/README.md for stage meanings and safe deployment.
This is not an Amiga or Kickstart kernel.


## Physical Pi 5 HDMI hardware acceptance: STEP 9 (2026-11-01)

User-reported physical Pi5 v0.5 completed STEP 9; the native ARM64 JIT
alias was executed and re-executed after modification. **This is a
diagnostic pass, not a working Kickstart or 68K Amiga.**
See `pi5/docs/PI5_HARDWARE_ACCEPTANCE_2026-11-01.md`.

Next: `pi5/romtest` provides isolated E0/F8 ROM read maps, reset
overlay decoding, synthetic tests and read-only inspection of user
Kickstart. The ROM itself is not copied into this repository.

```sh
make -C pi5/romtest test
make -C pi5/romtest arm64
```


## Native Emu68 1.119 Pi5 hardware gate (November 2026)

The v0.7 E-UAE interpreter detour was REJECTED. Genuine Emu68 is the
required Pi5 runtime. The new, separately built native Emu68 path is:

    make -j4 -C pi5/jit test
    make -C pi5/emu68gate check

The NEW hardware candidate pi5/emu68gate/build/frf-pi5-emu68-gate.img
embeds the genuine Emu68 big-endian AArch64 JIT ELF, not E-UAE.
Its LE firmware/HDMI bootstrap switches to BE with MMU off, then
the BE side creates its own MMU, publishes real Emu68 JIT code through
W^X aliases and validates a true four-opcode 68K translation. A real
Pi5 boot of this new candidate is still REQUIRED before any claim
about Emu68 running on the Pi5.

The existing physical v0.7 card test ran the WRONG E-UAE interpreter;
it does NOT demonstrate Emu68 operation. Read pi5/emu68gate/README.md.
Pi3 and Pi4 development and backups are not to be modified.



### Native Emu68 Pi5 FAIL 6: v0.2 diagnostic candidate

User-reported physical v0.1 returned to HDMI and displayed
FAIL 6 / FAIL NATIVE EMU68 JIT GATE. The number 6 is the last
checkpoint, not the return status. Genuine BE Emu68 translator is
still unverified on physical Pi5.

Build v0.2 diagnostics WITHOUT touching the installed card:

    make -C pi5/emu68gate -f Makefile.v02 check
    make -j4 -C pi5/jit test
    python3 pi5/emu68gate/stage_v02_packages.py

Read pi5/emu68gate/README_v02.md for interpreting exact BE
failure code and stage markers. The v0.2 hardware image is isolated
in pi5/emu68gate/build02 and requires a new physical hardware run.


### Emu68 Pi5 v0.3 cache handoff (physical test pending)

Physical v0.2 returned code 0 but showed only phase 2, consistent
with dirty BE MMU cache lines not being cleaned before LE mode.
The new v0.3 cleans/invalidate the diagnostic status to PoC using
DC CIVAC and DSB SY, and switches off M/C/I together. The Emu68
translator/JIT remains unchanged and passes BE QEMU tests.
See pi5/emu68gate/README_v03.md.
The new image has NOT been tested on real Pi5; the card still holds v0.2.


### Native Kickstart ROM v0.4: genuine Emu68 1.119

User-reported v0.3 native Pi5 Emu68 JIT PASS. v0.4 implements bounded
real Kickstart ROM entry execution through the SAME Emu68 translator
(not E-UAE). Firmware maps user's separate 1MiB E0/F8 Kickstart ROM
from initramfs at 16MiB; LE checks FDT, CRC, reset PC. BE maps guest
ROM pages RO/XN and translates the ROM entry F800D2. Five real ROM
instructions pass qemu-aarch64_be; the pending physical Pi5 gate
tests only the first instruction and is not a full Workbench boot.
Read pi5/emu68gate/README_v04.md for commands and exact checkpoints.


### v0.6 bridge ABI repair — physical v0.5 FAIL 0x15

The actual Pi5 v0.5 returned ERROR 0x15 (decimal 21), meaning the
BE MMU startup guard rejected ROM parameters. Disassembly confirmed
the little-to-big-endian ARM64 bridge omitted x1=ROM_PA and
w2=ROM_BYTES. v0.6 repairs that exact argument shuffle and shares
the assembly macro with a passing qemu-aarch64 ABI test. Genuine
BE Emu68 1.119+PiStormAGA AGA119 code is byte-identical to v0.5;
the old hardware v0.5 failure did not implicate the chipset core.
See pi5/emu68gate/README_v06.md. Physical hardware test pending.


### v0.7 x2 stack clobber — root cause of v0.6 identical 0x15 failure

BE entry's first three instructions used x2 to establish the stack,
destroying the ROM length argument even after v0.6 had corrected the
LE bridge. New be_start_v07.S uses x9, retaining x2=1048576.
QEMU BE reproduces code 21 with old BE entry and passes with fixed
production entry; all local hardware-image host gates pass.
v0.7 Pi5 physical test pending. See README_v07.md.
