# Pi5 native Emu68 1.119: genuine Kickstart v0.4

The user reported native Emu68 BE JIT v0.3 PASS on the physical Pi5.
This candidate extends that verified gate with the user's original
1MiB combined E0/F8 ROM, NOT an E-UAE interpreter.

## Exactly what this candidate does

- Pi5 firmware preloads the private kick31.rom file at PA 0x01000000
  using: initramfs kick31.rom 0x01000000
- Little-endian HDMI preflight verifies FDT chosen initrd range, exact
  size 1048576, CRC32 0x9C3CCD2E, E0/F8 headers and F8 reset PC.
- BE Emu68 MMU maps ROM E0 at guest 0x00E00000 and F8 at 0x00F80000
  as ARM RO+XN pages. The ROM is not embedded in the kernel.
- Original Emu68 1.119 translates first REAL Kickstart instruction
  0x00F800D2: LEA.W $0400,A7; executes one translated 68K opcode
  with native AArch64 JIT, checks PC=0x00F800D6 and A7=0x00000400.
- Original four-instruction synthetic JIT gate and CRC checks still
  execute first; the v0.3 BE-to-LE cache visibility fix is preserved.
- HDMI diagnostics report both synthetic JIT and genuine ROM results.
- The rest of Kickstart boot is intentionally gated: no AGA/MMIO
  exception dispatcher, Paula audio/DMA, CIA, floppy or USB yet.

The actual local ROM metadata says Amiga OS 3.9-era ROM although the
filename is kick31.rom. User source SHA256:
62a2c04bd94933aff43f5b5c00279ed05643663ebccaf61fe40c176497375833

## Stronger independent host regression

With the same original Emu68 translator, QEMU AArch64 BE has executed
the first FIVE real ROM instructions with correct state:
- PC F800D2 LEA.W $0400,A7 -> A7=00000400
- PC F800D6 LEA.L $F80000,A0 -> A0=00F80000
- PC F800DC MOVEQ #-1,D1 -> D1=FFFFFFFF
- PC F800DE MOVEQ #1,D2 -> D2=00000001
- PC F800E0 MOVEQ #0,D5 -> D5=00000000
Final PC=00F800E2; 5 guest instructions, correct CRC and zero
unsupported test stubs. This is not yet physically executed on Pi5
by the v0.4 one-opcode hardware candidate.

## Build and test

    cd ~/Documents/Amiga/AGA-PISTORM-Pi5-dev
    make -j4 -C pi5/jit test
    make -C pi5/emu68gate -f Makefile.kickstart-qemu test
    make -C pi5/emu68gate -f Makefile.kickstart-five test
    make -C pi5/emu68gate -f Makefile.v04 check

The host firmware FDT parser test (kick_fdt_test.c) checks exact
16MiB through 17MiB preload range and rejects corrupt DTB headers.

## Hardware test after user returns SD card to Studio PC

The small Pi5 card has FAT32 UUID 54C5-87DF. Preserve the current
v0.3 Emu68 JIT and Pi4 backups on DATA-STORE26 before replacing
any active image. Do not touch /dev/sde2 or Pi3/Pi4 source trees.

Expected physical report:
  PASS: PRIVATE KICKSTART ROM 1MB E0/F8
  KICKSTART CRC32 9C3CCD2E; RESET PC 00F800D2
  KICKSTART ROM PHASE 6; 68K OPCODES 1; ARM OPCODES >0
  NEXT PC 00F800D6; A7 00000400; INSN COUNT 1
  KICKSTART COMPLETE MARKER 0x4B ('K')
  The original synthetic JIT gate also completes, STEP 9 green.

IMPORTANT: THIS IS NOT A FULL KICKSTART/WORKBENCH/GUI BOOT YET.
Real 68K exception/reset/memory switching, Chip RAM, AGA, Paula,
CIA, floppy/ADF and RP1 USB need additional integration. Do not
claim otherwise until a physical test shows the real Amiga boot UI.

Original Emu68 donor is not modified; private ROM is not committed,
embedded in kernel or included in distributable source ZIP.
