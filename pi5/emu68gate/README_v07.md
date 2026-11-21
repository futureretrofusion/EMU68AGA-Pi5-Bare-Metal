# FRF Pi5 Native Emu68 1.119 + PiStormAGA 1.119 v0.7

## Physical evidence: v0.5 and v0.6 both FAIL 6, code 0x15 (21 decimal)

The first investigation correctly found an ARM64 argument-forwarding error
in the little-endian bridge. v0.6 fixed that bridge only, but did NOT fix
the separate and equally real argument corruption in the big-endian entry
itself. The user's physical v0.6 test showed precisely the same error.
We now have definitive compiled-assembly and QEMU regression evidence.

Original production big-endian entry (be_start.S):

    adrp x2,__be_stack_top
    add  x2,x2,:lo12:__be_stack_top
    mov sp,x2
    b emu68_be_entry

But the BE entry's arguments are x0=report, x1=rom_pa, w2=rom_bytes.
The code overwrote x2, the ROM byte length, with __be_stack_top
(0x7a7000), so the C be_mmu_setup function rejected it and returned
one, subsequently converted to physical error 20+1=21 (0x15).
This explains why v0.6 still failed even with the LE bridge fixed.

## v0.7 correction

Production be_start_v07.S instead uses caller-clobbered scratch x9:

    adrp x9,__be_stack_top
    add  x9,x9,:lo12:__be_stack_top
    mov sp,x9
    b emu68_be_entry

This preserves all three Emu68 arguments. The v0.6 LE bridge continues
to pass correct x0/x1/x2 and remains unchanged.

## Nontrivial passing tests

- make -C pi5/emu68gate -f Makefile.test-abi-v06 test:
  actual 64-bit ARM LE user-mode bridge passes correct parameters.
- make -C pi5/emu68gate -f Makefile.test-be-entry-v07 test:
  compiles the REAL original big-endian be_start.S and requires
  it to fail with EXACT code 0x15 (exit 21). Compiles the REAL fixed
  be_start_v07.S, executes it under qemu-aarch64_be with matching C
  Emu68 argument signature, requires return zero. Confirms actual
  v0.7 production BE object disassembly uses x9, never x2.
- make -C pi5/emu68gate -f Makefile.v07 host-test:
  full integrated Pi5 firmware, real Emu68 ARM64 BE JIT, actual
  Kickstart instruction QEMU checks, ROM FDT and ABI tests, all passed.
- make -C pi5/chipset119 test: original donor Paula/Copper/AGA,
  user's genuine SysInfo ADF MFM Paula DMA into 68K Chip RAM and
  USB-HID-report-to-Amiga-register tests passed.
- make -C pi5/jit test: native BE Emu68 JIT regressions pass.
- Byte comparison confirms ONLY the first 16 bytes of the
  original 3,829,760-byte big-endian payload changed between v0.6
  and v0.7. Original genuine Emu68 and PiStormAGA core unaffected.

## Install media

v0.7 kernel: build07/frf-pi5-emu68-sysinfo-v07.img.
Boot config: config_v07.txt.example.
Unmodified PRIVATE user Kickstart ROM + SysInfo ADF bundle:
build05/PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin.

Physical Pi5 v0.7 NOT YET TESTED. The SD card is still in the Pi5.
DO NOT assert completed graphical Kickstart, SysInfo GUI or physical
RP1 USB mouse. Those are not yet implemented. USB HID decoding and
virtual DF0 DMA have been tested off-device.

When the SD is returned to Studio PC, verify UUID 54C5-87DF, back up
v0.6 first to DATA-STORE26, verify all SHA-256 and unmount safely.
Never change Pi3/Pi4 projects or write private ROM/ADF to GitHub.

## Next hardware gate expected

STEP 6 must pass with Emu68 native 68K JIT counters nonzero.
STEP 9 should show original AGA119 core phase 6, inserted DF0=1,
one real PAL frame and SysInfo ADF Paula DMA=1. This is a hardware
integration checkpoint, not a graphical boot.
