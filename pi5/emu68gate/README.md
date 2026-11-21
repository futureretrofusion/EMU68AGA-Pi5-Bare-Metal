# FRF Pi 5 — native Emu68 AGA 1.119 BE JIT hardware gate v0.1

This Pi5-only branch is the correction to the rejected E-UAE interpreter
experiment. It links the genuine Emu68 1.119 translation units; it does NOT
compile, link, or run E-UAE. Pi3/Pi4 original sources and releases are untouched.

## What the test actually does

- Genuine Emu68 M68K_GetTranslationUnit translator, generated AArch64
  opcode emitters, CRC and execution capture.
- Four 68K opcodes: MOVEQ #5,D0; MOVEQ #7,D1; ADDQ.L #1,D0; MOVEQ #9,D1.
- Expected native execution: D0=6, D1=9, PC advanced 8, four instructions.
- Independent LE firmware/HDMI frontend and real BE Emu68 ELF at PA 0x400000.
- Requires EL1 MMU to be OFF before switching SCTLR_EL1.EE. BE code builds its
  OWN BE-encoded page tables and disables its MMU before returning to LE.
- Emu68 JIT aliases: RW/NX 0x20000000 and RO/X 0x1020000000.
- Checks framebuffer does not overlap the loaded BE binary; tests with HDMI
  first and UART fallback where available.
- No user-owned Kickstart ROM or SysInfo ADF in this image.

## Run on the Studio PC

    cd ~/Documents/Amiga/AGA-PISTORM-Pi5-dev
    python3 pi5/jit/prepare_donor.py
    make -j4 -C pi5/jit test
    make -C pi5/emu68gate check

The existing qemu-aarch64_be native Emu68 tests pass for four-opcode blocks,
68K flags, branch retranslation and CRC cache invalidation. The new firmware
container cross-builds with a BE Emu68 payload and passes static inspection.
THIS DOES NOT PROVE PHYSICAL PI5 BE SWITCH/JIT UNTIL HARDWARE BOOTED.

## Future hardware display

- Heading: FRF PI5 EMU68 / NATIVE BE JIT V0.1
- Stage 6 means about to enter the native Emu68 BE guest test.
- Stage 9 plus PASS: EMU68 1.119 AARCH64 BE TRANSLATOR means true JIT block
  with D0=6 D1=9 PC+8 and CRC validation completed on physical hardware.
- A frozen stage 6 or FAIL means the hardware gate did not pass.

## Caution

The earlier 128MB Pi5 boot card likely lacks enough free space for this
approximately 6.7MB image. Nothing in this build writes to any SD card.
Verify device identity, preserve all existing backup folders, and prepare an
appropriately sized dedicated test card before physical installation.

The BE payload contains TEST-ONLY allocator/cache service stubs from the
existing Emu68 QEMU test harness; unsupported runtime calls are counted,
not treated as production implementations. No full Emu68 startup, 68K memory
map, Kickstart reset, AGA display, DF0 ADF boot or RP1 USB mouse is claimed.
Those are the next real integration gates; E-UAE is not part of that path.

Original Emu68 donor under .donors/emu68-aga119 is MPL-2.0; Pi5 gate sources
are in pi5/emu68gate. The old bootmedia private ZIP includes user ROM bytes
and must not be shared or confused with this native Emu68 package.
