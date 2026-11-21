# FRF Pi5 — native Emu68 + original PiStormAGA 1.119 + SysInfo ADF v0.5

## What this release is

An ISOLATED Raspberry Pi 5 bare-metal ARM64 BIG-ENDIAN Emu68
hardware-integration candidate. It runs the original Emu68 1.119
68K-to-ARM64 JIT, not an E-UAE CPU replacement.

The same BE executable also links the ORIGINAL PiStormAGA 1.119
custom chip subsystem from ../../core/src: AGA Copper, sprites,
bitplane renderer, Blitter, Paula four-channel audio, disk MFM and
virtual DF0. The user's exact SysInfo.adf and original E0/F8
Kickstart ROM are bundled only into a PRIVATE firmware asset.

**It is not yet a complete bootable Workbench/SysInfo Amiga.**
A hardware USB mouse is NOT yet enumerated: the HID-to-Amiga
register layer is integrated but Pi5 RP1 PCIe xHCI has not been
connected. Full 68K reset/exception/MMIO trap and CIA timer handling
are still needed for Kickstart to run continuously into the GUI.

## Real components now integrated

- Known working Pi5 Emu68 BE/LE MMU/cache transition from v0.3.
- Native Emu68 genuine 68K JIT synthetic test (4 instructions) and
  real Kickstart F8 first-instruction test (F800D2 -> F800D6).
- Actual 2MiB Chip RAM mapped at guest 68K address 0x00000000 and
  from the AGA core at physical 0x02000000 (one backing allocation).
- Real original PiStormAGA 1.119 module compiled for AArch64 BE.
- AGA heap 8MiB at physical 0x02800000, RW/XN via independent
  4KiB BE page tables. Never reuse a Pi3/Pi4 HVS MMIO address.
- Firmware-preloaded private asset at physical 0x01000000; single
  header/ROM/ADF blob, exact 1,953,792 bytes:
  - Header 4,096 bytes, FRF5AGA1, LE version/offset/len/CRC32 fields.
  - Original combined E0+F8 Kickstart 1,048,576 bytes.
  - Original SysInfo.adf 901,120 bytes (AmigaDOS DD disk).
- Firmware FDT range, all CRC32s, both ROM headers, ROM entry
  and ADF root/header checked before the BE JIT entry.
- Guest E0 0x00E00000 and F8 0x00F80000 as separate RO/NX mappings.
- Donor DF0 virtual drive inserts real SysInfo ADF as write-protected.
- Donor Paula MFM DMA writes real ADF words into guest Chip RAM
  at offset 0x1000 and raises INTF_DSKBLK.
- Donor AGA generates a real PAL frame and calls its frame callback.
- Classic USB HID BOOT mouse report parser is connected to donor
  JOY0DAT, CIA-A button and POTGOR register read paths.
  **This is an input interface, NOT a live USB controller driver.**
  On the Pi5 v0.5 test input packets stay ZERO; no fabricated motion.

## Tests performed on Studio PC

    make -j4 -C pi5/jit test
    make -C pi5/chipset119 test
    make -C pi5/emu68gate -f Makefile.kickstart-five test
    make -C pi5/emu68gate -f Makefile.v05 check
    python3 pi5/emu68gate/pack_private_sysinfo_v05.py

All passed. In particular the independent ARM64 BE core test opened
THE USER'S REAL /home/fff2025/Downloads/SysInfo.adf, inserted it into
PiStormAGA DF0, spun the virtual motor, enabled disk DMA, copied real
MFM words into 68K Chip RAM and verified completion IRQ. HID mouse
reports are tested including signed X/Y, left/right and invalid input.
The native BE Emu68 JIT regression passes correct 68K execution/flags
and source mutation CRC.

## Hardware test acceptance (NOT YET PERFORMED)

New image: pi5/emu68gate/build05/frf-pi5-emu68-sysinfo-v05.img
Private asset: pi5/emu68gate/build05/PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin

Expected HDMI:
- FRF PI5 EMU68 / AGA119+ADF V0.5
- PASS: PRIVATE KICKSTART ROM 1MB E0/F8
- PASS: REAL SYSINFO ADF 880KB PRELOADED
- KICKSTART first ROM opcode and genuine Emu68 four-opcode gate pass
- AGA119 CORE PHASE = 6
- AGA119 SYSINFO DF0 = 1
- AGA119 FRAMES >0
- SYSINFO PAULA DF0 DMA = 1
- AGA119 CHIP RAM BYTES = 0x00200000
- MOUSE HID REPORTS = 0 (expected without physical RP1 USB transport)
- Stage 9 PASS only after the above gates.

The v0.5 image neither attempts unbounded Kickstart execution nor
claims the actual Amiga monitor display. If a kernel FAILs, photograph
its error and phase rather than substituting E-UAE or rolling back
to an unrelated Pi3/Pi4 build.

## Unfinished requirements for the user's full request

1. Port/employ a genuine RP1 PCIe xHCI bare-metal host controller
   with mouse descriptor/endpoint enumeration and polling, feeding
   the existing pi5_aga119_hid_mouse() entry. No mouse should be
   claimed active before physical report counts advance.
2. Route 68K translated-memory and exception vectors to the original
   PiStormAGA register/MMIO trap paths including CIA timer/keyboard
   and 68K reset overlay. The donor original Pi3/Pi4 glue uses
   physical Amiga bus passthrough that cannot be used on a
   standalone Pi5.
3. Run the actual Kickstart boot sequence with synchronized
   68K cycles, Paula/CIA/AGA IPL and DF0 ADF DMA, rather than
   a fixed number of test opcodes.
4. Present the original AGA 800x286 frame output on the Pi5 HDMI
   framebuffer with proper pixel conversion and timing.
5. Boot SysInfo graphical UI and verify live USB mouse motion
   and both buttons on the physical Pi5.

## Safety and provenance

Only pi5/emu68gate and pi5/chipset119 are changed. Production
Pi3/Pi4 code and donor original AGA 1.119 source remain untouched.
Private Kickstart/ADF media must NEVER be pushed to GitHub. The
currently proven Emu68 v0.3 card image must be backed up externally
before swapping to unverified v0.5.

PiStormAGA core is GPL-2.0-only; original Emu68 is MPL-2.0.
Licensing and source notices remain intact. There is no E-UAE CPU.
