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
