# Pi 5 first-stage debug-header UART diagnostic

**Experimental hardware candidate; not yet tested on a Raspberry Pi 5.**

Build on the Linux studio PC:

```sh
make -C pi5/boot
make -C pi5/boot check
```

Output: `pi5/boot/build/frf-pi5-diag.img` and an ELF with symbols.

### Design

- AArch64 standalone image linked at 0x80000, entered at `_start`.
- Firmware passes a device-tree pointer in x0; print it without dereferencing it.
- Only processor affinity 0 enters C; other cores park in `wfe`.
- Stack is 16-KiB and BSS is zeroed in assembly.
- Early UART is the **BCM2712 3-pin debug header** PL011, 0x107d001000.
- UART clock/baud configuration is inherited from firmware; do **not** write GPIO or RP1 PCIe registers.
- UART transmit wait is bounded; no false claim of working I/O is made if UART is absent.
- No JIT, AGA framebuffer, SD/eMMC or USB is yet implemented.

### Later physical test (only with a spare Pi5 test card)

Copy the image to a separate Pi 5 FAT32 boot partition and use the provided
`config.txt.example` settings. Other firmware/DTB files may be needed depending
on the Pi5 firmware used. Attach a 3.3V serial Debug Probe to the dedicated
3-pin UART connector (not GPIO UART pins); monitor 115200 8N1.

Expected banner starts `FRF Emu68AGA Pi5 -- ARM64 early boot diagnostic v0.2`.

Do NOT modify a working Pi3/Amiga/PiStorm boot card. Do NOT deploy this as
an Emu68 kernel. A host cross-compile is not a hardware test.

Reference: Raspberry Pi config.txt documentation and early serial console
`earlycon=pl011,0x107d001000,115200n8`.
