# FRF Pi 5 HDMI Stage Debug v0.5

Pi5-only hardware-test diagnostic. Not a Kickstart loader, Amiga emulator,
Pi3 kernel or Pi4 kernel. The first physical Pi5 test (v0.4) displayed
only the beginning of the FRF PI5 HARDWARE DIAGNOSTIC title; no further
text appeared. This proves some HDMI framebuffer scanout is available,
but does not yet prove an EL1/MMU/JIT success.

## Why v0.5 is different

- Draws to HDMI before UART, and skips UART when HDMI is available.
- Flushes framebuffer changes using ARM DC CVAC + DSB SY so the GPU can
  see CPU-written cache lines; prior build used only a DSB.
- Draws a large checkpoint digit at the TOP RIGHT, with a progress stripe
  under the header. It remains visible even if the scrolling log fails.
- Red FAIL/digit on detected error, green STEP 9 on full success.
- Clears only the top of the image rather than the entire 4K framebuffer,
  and uses a shorter heading so the screen does not clip it.

## What the large stage digit means

| Number | Last reached program stage |
| --- | --- |
| 0 | HDMI framebuffer and heading have initialized |
| 1 | Main program resumed after HDMI initialization |
| 2 | Initial messages and CPU CurrentEL read |
| 3 | Entered EL1 and installed exception vectors |
| 4 | Prepared the 4KiB EL1 MMU page tables |
| 5 | Mapped the HDMI framebuffer into MMU tables |
| 6 | ABOUT TO enable MMU (amber stripe) |
| 7 | Returned from MMU enabling successfully |
| 8 | ABOUT TO run ARM64 JIT alias executable code |
| 9 | Both ARM64 JIT runs, including modification, passed (green) |

Red FAIL plus a digit means an explicit error at that stage.
A frozen digit without FAIL means code may have stalled in that stage.
No digit suggests a problem in the framebuffer drawing itself.

## Studio PC build and tests

    cd ~/Documents/Amiga/AGA-PISTORM-Pi5-dev
    make -C pi5/hwtest check
    make -C pi5/hwtest -f Makefile.screen test
    make -C pi5/hwtest -f Makefile.test test
    make -j4 -C pi5/jit test
    python3 pi5/hwtest/stage_package.py

Artifacts remain in pi5/hwtest/build:

    frf-pi5-stage.img
    frf-pi5-stage.elf
    FRF_PI5_HDMI_STAGE_DEBUG_v0.5.zip

All cross-compile and QEMU checks are host-side. Actual Pi5 display
and MMU/JIT test stages still require a physical run.

## Using the same Pi4 card previously repurposed for Pi5

Boot FAT32 device identity UUID: 54C5-87DF.

The 435 original Pi4 boot files (including Kickstart) are preserved:

    FAT32/bak/pi4_original_2026-11-01_1659/
    DATA-STORE26/PI5_CARD_BACKUPS/PI4_54C5-87DF_PRE_PI5_2026-11-01/

Do not overwrite either backup, the Pi4 source, the card's second
partition or the separate v0.4 and v0.3 Pi5 test ZIPs.

When the SAME card is returned to the Linux PC and UUID verified,
move the current boot-root config.txt and frf-pi5-hdmi.img into a NEW
bak/pi5_hdmi_v04/ folder, then copy the v0.5 package's config.txt and
frf-pi5-stage.img to boot root. Leave the Pi5 device trees and overlays
unchanged. Safely unmount, connect HDMI0, and power on.

Photograph the whole screen, showing the large stage digit and
full-width coloured bar. No serial debug adapter is needed for that.

## Still incomplete

The Emu68 AGA 1.119 JIT translator is BE AArch64; this initial firmware
kernel is LE AArch64. The full 68K runtime, reset vectors, Kickstart ROM
loader, Pi5 storage/USB and AGA chipset remain unintegrated.
