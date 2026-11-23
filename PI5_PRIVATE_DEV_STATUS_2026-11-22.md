# EMU68AGA Pi 5 — PRIVATE DEVELOPMENT SNAPSHOT

STATUS 22 NOVEMBER 2026: EXPERIMENTAL NATIVE EMU68 BIG-ENDIAN AARCH64 JIT
This is NOT yet a validated Pi 5 Kickstart / SysInfo / Workbench boot, nor
a public or production Pi 3 / Pi 4 compatible release.

## Current work
- Native Emu68 A64 JIT with original donor TLSF and AGA-Storm 1.122 core.
- v1.21: donor TLSF JIT allocator.
- v1.22: VHPOSR beam position from Pi 5 CNTVCT; Kickstart advances.
- v1.23: real ROM write failure ESR=0x9600004F, FAR=0x00F80000,
  ELR=0x102001A1D4. Both RX and RW show 0x790000C4 (STRH W4,[X6]).
- v1.24: one-shot (NOT production) diagnostic ROM write-ignore test.
- v1.25: per-instruction JIT A64 offset -> original 680x0 PC/opcode map,
  preserved after final TLSF realloc. Reports precise originating guest
  opcode on the fatal page. Build and host/QEMU tests passed; actual Pi 5
  physical boot of v1.25 remains UNVERIFIED.
- The original 1 MiB Kickstart RAM probe at 0xF80272 contains a 68K
  MOVE.L D1,(A3) to ROM at $F80000; isolated native QEMU test passes.
  That isolated translation generates a 32-bit STR, whereas the hardware
  failure generated STRH. Do NOT claim the fault originated at F80272
  until the v1.25 source map proves it.

## Build

Source root: pi5/emu68gate
Current Makefile: pi5/emu68gate/Makefile.v125

  cd pi5/emu68gate
  make -f Makefile.v125 -j4 all host-test

The build requires an AArch64 big-endian cross GCC, AArch64 little-endian
compiler, DT compiler, QEMU and compiled donor JIT objects from
pi5/jit_pi5_gcc153/build. Those generated objects/toolchains are omitted.
The versioned local Makefile and donor source are included. Some host tests
refer to the user's *private* local Kickstart ROM path; users must supply
their own legally obtained Kickstart media and adjust paths accordingly.
This snapshot is source-complete for current local development, but a
fresh-checkout fully reproducible build has not been proven.

## Principal source paths

pi5/emu68gate/M68k_Translator_pi5_v125.c
pi5/emu68gate/pi5_jit_guestmap_v125.h
pi5/emu68gate/pi5_aga_sync_mmio_v125.c
pi5/emu68gate/dev_sdlog/be_start_v125_guestmap.S
pi5/emu68gate/be_payload_v125.c
pi5/emu68gate/le_main_v125.c
pi5/emu68gate/Makefile.v125
pi5/chipset122/core/
.donors/emu68-aga119/src/
.donors/emu68-aga119/include/

No commercial Kickstart ROM, ADF/HDF, SD image, BIOS dump, API token,
password, keyring or unrelated private media is committed.
The source includes third-party MPL-2.0 material retaining its copyright
and license notices. Keep this GitHub repository PRIVATE.


## v1.26 native ROM-bus correction (host/QEMU verified 2026-11-22)

The latest test kernel is now built by pi5/emu68gate/Makefile.v126.
Unlike the earlier one-shot ROM-write probe, v1.26 handles precisely decoded
native byte/word/longword stores to read-only Kickstart windows as physically
ignored Amiga ROM-bus writes. The original native EMU68 JIT, source map, donor
TLSF and AGA-Storm 1.122 chipset are retained. Strict decoder 32/32 host
checks and actual Kickstart F80272 native-QEMU generated store test passed,
as did the full host suite. This is a hardware-test candidate, NOT proof of
successful boot on an actual Pi 5. See
pi5/docs/PI5_V126_ROMBUS_DEV_STATUS_20261122.md for exact registers,
source, acceptance criteria and safe SD installation guidance.


## Pi 5 v1.27 FMOVEM helper-call regression correction (hardware test pending)

A real Pi5 v1.26 boot showed an AmigaDOS window before an EL1
instruction abort at 0x7FF0000000000000. The last recorded JIT
source was Kickstart F81666 (FMOVEM.X FP0-FP7,-(A5)).
A native ARM64/QEMU regression that forces the helper pointer into
caller-saved X4 and eight NaN FP values **segfaults with the original
v1.26 FPU emitter** but **passes with v1.27**. All 680x0 Dn/An
registers, PC, eight extended-precision memory results and A5's
96-byte adjustment are checked.

The native FMOVEM emitter now preserves its live temporary GPRs
around each 96-bit FPU C-helper call. Its JIT allocation budget is
768 bytes only for FMOVEM; ordinary instructions retain 256 bytes.
The unchanged v1.26 ROM-bus, AGA 1.122, native EMU68/TLSF and
v1.25 forensic mapping are retained.

The complete host/QEMU suite passes. **Actual Pi 5 hardware boot
of v1.27 has not yet been tested.** See
pi5/docs/PI5_V127_FMOVEM_FIX_20261122.md for the old/new
reproducer, build, regression and safe boot-card instructions.


## Pi 5 v1.28 — 680x0 return-frame alignment + sprite cursor palette diagnostics

Actual Pi5 v1.27 reached AmigaDOS and 135 AGA frames but stopped at
native JIT exit6 during the Kickstart F81A72 ROM helper.
The old diagnostic rejected 32-bit 680x0 stack return frames unless
A7 was 4-byte aligned. v1.28 correctly accepts any EVEN address and
reads return words bytewise when A7 mod4==2. The original frame guard
remains active for genuinely invalid values. Exact saved SP and return
word are printed before the fatal stop.

The user also expects a RED Amiga mouse cursor. Original AGA pointer
hardware uses COLOR17-COLOR19, and the core 11-case palette regression
passes. The Pi5 HUD and the fatal report now show the *actual* live
COLOR17/18/19 RGB values and BPLCON3/4. We deliberately did NOT
force the cursor red before confirming why the live palette differs;
doing that could break Amiga sprite/palette compatibility.

The full build + host/QEMU suite passes, including v1.27 FPU, v1.26
ROM-write and original donor 8,192-unit TLSF regressions.
Physical Pi 5 boot of v1.28 is NOT YET VERIFIED.
Full details: pi5/docs/PI5_V128_STACKFRAME_CURSOR_20261122.md


## Pi5 v1.29 — SysInfo palette diagnosis + native RP1 USB development

The Pi5 v1.28 successfully launches genuine SysInfo 4.4 via
the native BE AArch64 EMU68 JIT. Its display colours/pointer
are incorrect and no real USB mouse is available yet.

The v1.29 diagnostic adds live playfield COLOR0-6, sprite
COLOR17-19, BPLCON3/4 registers, plus RGB swatches OUTSIDE
the Amiga graphics picture. It preserves v1.28 AGA and
native CPU behavior. Original mouse COLOR17 already appears
to contain red; do not hardcode a colour replacement.

The Pi5 RP1 USB work has two distinct pieces:
- FDT discovery of RP1's two DWC3 nodes, bounded xHCI
  capability decoder, HID boot-mouse descriptor parser,
  all tests PASS. Physical RP1 MMIO/DMA is NOT enabled yet.
- A coherent byte-oriented LE-to-BE real HID-event mailbox
  format, host and BE-QEMU PASS, but no live RP1 producer
  is linked to the EMU68 guest yet.

A separate checkout of GPLv3 Circle at 20bc310 compiled
its proven Pi5 standalone mouse demo, but it is NOT part
of the private Emu68 codebase and is NOT a working mouse
within SysInfo.

Full host/QEMU tests PASS. v1.29 physical Pi5 boot remains
UNVERIFIED. The working v1.28 image is preserved.
See pi5/docs/PI5_V129_USB_PALETTE_STATUS_20261122.md.


## Pi5 v1.31 — REAL mouse/fan hybrid + physical RGB test candidate

The 116.5GB Pi5 SD FAT32 now selects a combined owner-local Circle RP1
native xHCI USB host, GPIO45 Active Cooler and the original native
EMU68 AArch64 big-endian JIT/AGA on ARM core1. Source-only v1.31
restores physically correct red/blue ordering. The 31-case RGB test,
12,690-event FIFO tests and all existing JIT/AGA/CIA/FPU regression
tests pass. **Physical Pi5 USB/fan/colour boot still unverified.**

The high-address Circle GPLv3 hybrid binary was installed locally as
a private hardware test, NOT uploaded or redistributed in GitHub.
See pi5/docs/PI5_V131_USB_FAN_RGB_HARDWARE_TEST_20261122.md
for measured SHA256 and safe rollback to v1.29.

## Pi5 v1.34 — late-RP1 USB and cooling fan boot diagnostics

Real Pi5 v1.31 combined Circle/EMU68 image gave a BLACK SCREEN.
Rather than blaming the known-working EMU68 JIT, v1.34 postpones
Circle PCIe/RP1 init until after HDMI/UART/LED diagnostics start,
and allocates GPIO45 fan controller only after successful native
USB setup. Same exact native v1.31 EMU68 BE JIT + AGA payload.
Includes nine ACT LED boot/error patterns to locate failures.
Build and byte validation PASS. Physical Pi5 status UNVERIFIED.

Local boot image and separate GPLv3 Circle patch (not distributable
combined binary) are in Studio-Main Downloads folder
EMU68AGA_PI5_V134_LATE_RP1_USB_BOOT_DIAG_20261122.
Card has v1.34 installed with both v1.31 and v1.29 retained.
See pi5/docs/PI5_V134_LATE_RP1_BOOT_TRACE_20261122.md.

## Pi5 v1.37 — original Workbench first, Pi4 bare-metal ARM-native USB

This source-only release candidate returns to firmware loading the
original native Emu68AGA from 0x00080000 with BE JIT @ 0x00400000
and original AGA chipset. It avoids Circle's black-screen regression.

The working Pi4 FRF native ARM xHCI host was ported for Pi5 RP1 dual
xHCI BARs, actual FDT onboard PCIe dma-ranges, Aff1 CPU1 and 68K
JOY0DAT/CIAA/POTGOR FIFO. LE USB worker boot is nonblocking: if RP1
fails the original Emu68/JIT/Workbench should still run. Noncacheable
ring + v131 R/B display correction. Fully linked native ARM64 with
BE ROM/JIT/AGA QEMU and Pi4 xHCI/HID test suite passing; full host
regressions green, but **hardware success remains unverified**.
No Pi5 SD card written; the currently inserted card is Pi4 R138.
Test image SHA256 and rollback described in pi5/docs.
Fan deferred until physical USB mouse works in Workbench.
