# FRF Emu68AGA Pi5 development state — hardware v0.5 PASS, ROM map scaffold

**Current: REAL RASPBERRY PI 5 HDMI STAGE 9 PASSED (user-reported
2026-11-01). The isolated LE AArch64 v0.5 boot test reached MMU enable,
RX JIT alias execution and post-modification JIT re-execution. Genuine
BE Emu68 AGA 1.119 translation tested separately under QEMU.
No physical Pi5 Kickstart/AGA/Emu68 runtime boot yet.**

## Local-only tree
`/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev`
Branch `pi5-dev`. No configured remotes; original Pi3 source and
Amiga boot media untouched.

## Completed
- Local source copy and Git history.
- Pi5 HAL host smoke test.
- AArch64 little-endian early UART diagnostic, ELF entry 0x80000.
- AGA 1.119 portable C chipset imported and tested on Linux and compiled
  as AArch64 objects; PAL/NTSC, gamma and virtual floppy API smoke passed.
- Emu68 pinned original `0ba3a899341dee958332a4182911861420b03bff`
  cloned locally into ignored donor folder; full official 1.119 patch applied
  to second *isolated* clone after `git apply --check`.
- Emu68 68K translator, all opcode emitters, register allocator, execution
  loop, JIT cache/exception modules compiled into `libemu68_jit_be.a`.
  No PiStorm board objects linked and no `AGA_PISTORM` hardware callback
  macro in this isolated object compilation.
- QEMU big-endian AArch64 test generates native code with the genuine
  Emu68 A64 encoder, executes, patches and executes again.
- QEMU test exercises distinct RW and RX virtual memory aliases on
  the same physical pages, with D-cache clean/I-cache invalidate barriers.
- Platform `jit_address` API validates mapping generation, range, alignment
  and overflow; host suite checks negative paths.
- `check_abi.py` confirms BE JIT and LE boot cannot currently be linked.
- Genuine Emu68 `M68K_GetTranslationUnit` QEMU BE AArch64 suite now executes
  four-opcode 68K blocks, checks D0/D1/SR/PC, BRA block exit/reentry,
  JIT_CONTROL invalidation, CRC32 source mutation and changed branch target.
- Independent `pi5/hwtest` LE AArch64 bare-metal image adds EL2-to-EL1
  entry, EL1 exception vectors, conservative 4KiB MMU page tables,
  RO/X text, RW/NX data/stack, isolated PL011 debug UART device page,
  two VA aliases to 16KiB ARM64 JIT backing pages, and genuine Pi5 JIT
  resolver/cache sync with modified native ARM64 code. Hardware pending.
- MMU descriptor test executes under QEMU AArch64 userspace and checks
  L0-L3 links, JIT shared PA/permissions, UART single-page device mapping,
  correct link base, and invalid PARange rejection.
- Pi5-only `FRF_PI5_EL1_MMU_HARDWARE_TEST_v0.3.zip` staged with firmware
  config, serial-only fallback, ELF symbols, checksums and instructions;
  no SD card writes, no Pi3/Pi4 source changes.

## Reproducible commands
```sh
python3 pi5/jit/prepare_donor.py
make -j4 -C pi5/jit test
make -C pi5 test
make -C pi5/boot check
make -C pi5/coretest test
make -C pi5/coretest arm64
make -C pi5/hwtest check
make -C pi5/hwtest -f Makefile.test test
python3 pi5/hwtest/stage_package.py
```

## Source provenance
AGA 1.119 donor ZIP SHA-256:
`3115b2458e83722595e523ae00931c731a3a0640f4d8774e01c66f3ae64d8e02`
1.119 Emu68 patch SHA-256:
`6ca18ac227bd2ad442ab07b32705759e9402025103b5d334ec90e29e17efff5a`
The build uses local Ubuntu GCC 15.2; FRF 1.119 notes identify
Arm GNU Toolchain 15.3.rel2 as tested for its BE vector kernel.

## Still outstanding
1. Physically boot the Pi5-only MMU hardware candidate on a **separate**
   test card, capture UART banner and the EL1 MMU/JIT dual-alias result;
   log ESR_EL1/FAR_EL1/ELR_EL1 if it aborts.
2. Transition from LE firmware boot to a compatible BE8 Emu68 kernel,
   or design a rigorously tested endian isolation mechanism.
3. Integrate Emu68 source/cache allocator with Pi5 MMU aliases without
   depending on Emu68's hardcoded `OR 0x1000000000` execution VA;
   add generation/eviction and mapping-change/MMIO tests.
4. Port full 68K memory and exception runtime, MMIO store exit behavior,
   plus full `MOVEQ/ADDQ/RTS` program execution on physical Pi5.
5. Pi5 AGA chipset runtime, display, SD/ADF, RP1 USB, audio and SMP.

A **Pi5 diagnostic-only** image exists. A bootable Amiga is not claimed.
No original Pi3 or Pi4 trees, mounted media or GitHub projects were changed.


## Pi5 HDMI hardware candidate v0.4

- Optional BCM2712 property mailbox framebuffer via HDMI0, with status
  stages and exception register displays in a large 5x7 bitmap font.
- Handles supported 16-bit RGB565 or 32-bit framebuffer responses;
  tests up to 40MiB framebuffer memory and arbitrary reported pitch.
- Maps only the allocated framebuffer pages using Normal Non-Cacheable
  RW/NX mappings when the Pi5 MMU is enabled.
- QEMU AArch64 tests pass for 16bpp and 32bpp text/bar graphics.
- QEMU AArch64 page-table test passes with 2MiB boundary-crossing
  framebuffer pages, no broad RAM mapping.
- Firmware framebuffer availability/HDMI scanout must still be physically
  tested; the older v0.3 serial-only MMU package remains intact.
- Kickstart loading is not implemented. Next stage: verify physical Pi5
  HDMI and MMU/JIT test, then integrate the BE Emu68 runtime, 68K memory,
  reset vectors and Kickstart ROM storage loader.


## Pi5 hardware feedback and HDMI stage-debug v0.5 (Nov 1, 2026)

Physical Pi5 reported only the start of the v0.4 HDMI heading. The
firmware and first-stage framebuffer scanout are therefore partially
functional; no MMU/JIT execution on actual Pi5 can be inferred.
New v0.5 adds large persistent STEP 0-9 indicator in HDMI header,
HDMI-first reporting, disabling UART if HDMI is active, explicit
framebuffer cache-clean to PoC and a red FAIL indicator. Original v0.4
and v0.3 ZIPs remain preserved. v0.5 still needs the card returned
and a physical Pi5 test. Kickstart is not supported yet.


## Physical Pi5 hardware result: STEP 9 PASS (2026-11-01)

The user reported all v0.5 screen stages passing and explicitly
confirmed STEP 9 and the normal terminal diagnostic text
`KICKSTART AND AGA NOT CONNECTED`. This is physical **diagnostic**
acceptance, not a Kickstart boot. See
`pi5/docs/PI5_HARDWARE_ACCEPTANCE_2026-11-01.md`.

New host-only `pi5/romtest` reads the existing user-owned 1MiB
Kickstart image without copying/distributing it and verifies primary
F8 bank, E0 extension and initial ROM overlay/header mapping.
It compiles as AArch64 freestanding code and runs synthetic native host
tests. Actual SD ROM loading, Emu68 endian integration and Kickstart
execution are outstanding.


## Corrected development path (November 1, 2026)

The physical Pi 5 screenshot from the v0.7 test confirmed execution of
2,400,000 68K instructions using an E-UAE interpreter. This was NOT the
requested Emu68 engine. User rejected the detour: E-UAE must NOT be used
as the Pi5 Amiga runtime. The v0.7 card contents remain unchanged until
another explicitly confirmed card update.

Current NEW Pi5-only native implementation:
pi5/emu68gate/ links the REAL Emu68 AGA 1.119 BE AArch64 translator
from the pinned local donor. Separate LE boot frontend, independent BE
MMU page tables, true Emu68 68K-to-AArch64 JIT with RW/RX aliases.
The source-only and image cross-build pass; BE genuine JIT QEMU
regressions (MOVEQ, ADDQ, flags, BRA, CRC) pass. Exact separate image:
pi5/emu68gate/build/frf-pi5-emu68-gate.img (~6.7 MiB).

This is a NEW hardware-test CANDIDATE, not physically validated yet.
The real Emu68 AGA 1.119 runtime still needs Kickstart E0/F8, full
68K memory and exception routing, AGA 1.119, DF0, HDMI and USB HID.
Never claim the previous E-UAE interpreter trace proves Emu68 was
running on the physical Pi5. Pi3/Pi4 sources and boot media untouched.

The ignored E-UAE source remains only as historical, isolated research,
not as a build dependency of pi5/emu68gate/.



## Native Emu68 Pi5 v0.1 physical gate result — 2026-11-01

The user physically booted the genuine Emu68 1.119 BE ARM64 hardware
gate and reported exactly: **FAIL 6 / FAIL NATIVE EMU68 JIT GATE**.
This is a real failed hardware acceptance, not STEP 9. The HDMI
step number is the pre-call checkpoint and NOT the BE error code.
The explicit FAIL line means the LE display frontend regained control,
but actual BE-phase/return diagnostics were not supplied.

Pi5-only new v0.2 at pi5/emu68gate/Makefile.v02 provides separate BE
phase, exact return/error, MMU subcode, native translator instruction
counts, emitted ARM code count, guest D0/D1/PC/SR/insn result and
unexpected test-only stub-call counts. The v0.1 binary and files are
unchanged. v0.2 cross-build and existing real Emu68 BE QEMU suites
pass, **v0.2 has not been physically tested**. It is diagnostic
instrumentation, not a confirmed fix.

The currently installed physical Pi5 card still holds v0.1. No card
mutation was performed while developing v0.2. Genuine Emu68 only;
the E-UAE fork is not part of this hardware gate. Neither Pi3 nor
Pi4 development trees were modified.


## Emu68 Pi5 v0.3 cache fix — physical v0.2 observation

The user's v0.2 physical screenshot reported BE RETURN=0, PHASE=2,
MMU subcode=0, ERROR=0, and all post-MMU status fields zero.
The BE code disabled MMU but did not clean its cached diagnostic
writes to Point of Coherency, making JIT success/failure unobservable.

The new Pi5-only v0.3 image adds DC CIVAC and DSB SY for the result
buffer BEFORE clearing SCTLR_EL1 M/C/I and returning to LE.
The genuine Emu68 1.119 JIT translator and unit tests are unchanged.
v0.3 compiled and passed Emu68 QEMU regressions plus ELF assembly
verification. Real Pi5 hardware acceptance remains **UNTESTED**.
Image pi5/emu68gate/build03/frf-pi5-emu68-gate-v03.img
The card currently contains v0.2; no Pi3/Pi4 modifications.


## Pi5 native Emu68 Kickstart v0.4 (2026-11-01)

The user reported that the genuine Pi5 Emu68 v0.3 native JIT hardware
gate PASSED. This is the next hardware milestone but no screenshot
was supplied to validate detailed counters independently.

Pi5-only v0.4 compiles the same genuine BE Emu68 1.119 JIT and
maps the user's actual owned 1MiB ROM into E0 and F8 68K addresses.
Pi5 firmware is configured to preload kick31.rom at 16MiB physical
memory, whose exact FDT /chosen range, CRC32 9C3CCD2E, reset entry
F800D2 and both headers are checked before Emu68 BE entry.

The original Emu68 JIT translates the real ROM first opcode at
F800D2 and the v0.4 hardware diagnostic has a bounded 1-instruction
capture that must yield A7=400 and PC=F800D6.
The local QEMU BE integration separately executed the first FIVE
real ROM instructions (F800D2 to F800E2) with verified registers,
instruction counts, JIT CRC and no unsupported test stubs.

No full Kickstart/Workbench boot or AGA/Paula/CIA/DF0/USB is claimed.
v0.4 hardware is UNTESTED and the physical card remains on v0.3.
Only Pi5 fork changed; Pi3/Pi4 development and media untouched.
User's private Kickstart bytes stay outside Git and source packages.


## Pi5 v0.6 exact native Emu68 ABI repair (November 2, 2026)

Physical v0.5 reported FAIL 6, FAILED JIT EXACT CODE 0x15 (21 decimal),
all completion counters zero. Source plus ARM64 v0.5 objdump establish
the bridge passed the report pointer as ROM_PA and ROM_PA as ROM_BYTES;
be_mmu_setup rejected these parameters before native JIT or chipset.

Pi5 v0.6 fixes x1=rom_pa and w2=rom_bytes in the ARM64 bridge, using
the same shared ABI-forwarding macro tested under qemu-aarch64.
Original BE Emu68 + PiStormAGA AGA119 bytes unchanged from v0.5,
as proven by byte-identical linked BE images. Local build, native JIT,
real user SysInfo ADF donor MFM DMA, mouse MMIO and ABI tests PASS.
Physical v0.6 test pending; the SD card is still in Pi5, not Studio PC.
No Pi3/Pi4 changes, no full Kickstart/USB-mouse GUI claim.


## Pi5 v0.7 physical 0x15 second register clobber (November 2, 2026)
v0.6 installed successfully, but hardware still FAILED code 0x15
and had zero Emu68 counters. Real BE entry code from original v0.6
clobbered x2 with stack pointer __be_stack_top before calling
emu68_be_entry(x0 report, x1 ROM physical, w2 ROM length).
The original BE assembly reproduced actual code 21 in QEMU AArch64 BE;
the corrected BE entry uses x9 and passed identical QEMU regression.
Full host-test PASS. Physical v0.7 still pending, SD still in Pi5.
See pi5/emu68gate/README_v07.md. No Pi3/Pi4 changes.
