# FRF Pi5 Native Emu68 + PiStormAGA 1.119 / SysInfo ADF v0.6

## The exact physical v0.5 failure

The user reported the Pi5 HDMI screen:

    FAIL 6
    FAIL NATIVE EMU68 AGA119
    FAILED JIT EXACT CODE 15
    ALL OTHER ENTRIES 000000000000000

The displayed EXACT CODE is hexadecimal: 0x15 = decimal 21.
The BE Emu68 entry computes 20 + be_mmu_setup() return value; the
MMU parameter guard returns 1 when ROM_PA or ROM length differs
from 0x01001000 / 1048576 bytes. It failed before enabling the BE
MMU and before executing a single guest Kickstart opcode.

The *exact* bug was observed in the physical v0.5 ARM64 objdump:

    mov x11,x0    ; x11 BE function target
    mov x0,x1     ; x0 report pointer
    mrs x10,sctlr_el1
    ...
    blr x11

The bridge forgot to shift both remaining arguments. Actual BE entry
signature was emu68_be_entry(report,rom_pa,rom_bytes), but x1 still
contained the REPORT pointer and x2 held ROM_PA instead of length.
Therefore the MMU guard returned 21 (0x15). There is no evidence
that the genuine JIT, Paula, CIA, AGA or ADF code failed at all.

## The v0.6 correction

This is a single-subsystem ABI correction. The shared *production*
ARM64 assembly macro be_abi_forward_v06.inc now forwards:

    Original LE: x0=entry, x1=report, x2=ROM_PA, w3=ROM_BYTES

    BE entry:    x0=report, x1=ROM_PA, w2=ROM_BYTES

Exactly:

    mov x11,x0
    mov x0,x1
    mov x1,x2
    mov w2,w3

Then the original, proven EL1 MMU-OFF little/big-endian trampoline
continues unchanged.

A real ARM64 QEMU userspace ABI test uses the same exact assembly
macro as the real bare-metal bridge and checks that the target receives
ROM_PA 0x01001000 and length 1048576, returning zero. It separately
injects the old wrong ROM pointer and confirms that the target returns
21, reproducing the observed physical fault code.

The ARM64 disassembly verifier checks the MOV register order before
BLR. Crucially, a byte-by-byte comparison of the full v0.5 and v0.6
BE executables proves the original genuine Emu68 1.119 JIT +
PiStormAGA 1.119 + ADF + mouse-register core was NOT modified.

## Build & local tests

    cd ~/Documents/Amiga/AGA-PISTORM-Pi5-dev
    make -j4 -C pi5/jit test
    make -C pi5/chipset119 test
    make -C pi5/emu68gate -f Makefile.kickstart-five test
    make -C pi5/emu68gate -f Makefile.test-abi-v06 test
    make -C pi5/emu68gate -f Makefile.v06 check

All currently PASS under ARM64 QEMU and offline cross-build/static
checks, including original SysInfo ADF MFM Paula disk DMA into guest
Chip RAM, AGA frame/IRQ and HID-to-Amiga mouse register conversions.

## Install only when the user returns the SD card

Kernel image:

    pi5/emu68gate/build06/frf-pi5-emu68-sysinfo-v06.img

Matching firmware:

    pi5/emu68gate/config_v06.txt.example

PRIVATE media (unchanged; user-owned Kickstart and real SysInfo ADF):

    pi5/emu68gate/build05/PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin

Before replacing a Pi5 card: positively identify boot FAT UUID
54C5-87DF, validate the v0.5 SHA, preserve v0.5 kernel/config and
all historical Pi4/Pi5 bak/ backups, verify the new v0.6 image/media
and unmount. The current card is still in the physical Pi5.
Do not overwrite the SD or any Pi3/Pi4 project without verification.
Never publish copyrighted user ROM or SysInfo ADF.

## Physical success target

- User ROM / SysInfo ADF preflight remains passing
- BE RETURN 0x0 and PHASE 0xB (11)
- real Emu68 four-opcode 68K JIT and original ROM entry pass
- AGA119 CORE PHASE 6
- SYSINFO DF0 1, FRAMES >0, SYSINFO PAULA DF0 DMA 1
- STEP 9 PASS rather than STEP 6 FAIL
- MOUSE HID REPORTS 0 still expected: RP1 USB controller not connected

## Do not overstate

v0.6 is NOT YET HARDWARE TESTED.
It does not yet boot continuously into Kickstart or SysInfo.
Real Pi5 RP1 USB xHCI controller enumeration and HID report transport,
68K reset/exception trap routing, CIA timer/keyboard handling and
actual AGA scanout to HDMI are separate unfinished steps.

The user specifically requires **real Emu68**, NOT E-UAE.
Only the isolated Pi5 source tree has changed. Pi3/Pi4 intact.
