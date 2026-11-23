# Pi5 native Workbench + bare-metal Pi4 xHCI USB port

EMU68AGA PI5 v1.37 - original Workbench + native Pi4 port USB mouse.

EXPERIMENTAL LOCAL PI5 HARDWARE CANDIDATE - USB NOT YET PHYSICALLY VERIFIED.
No Circle loader or Linux. ARM core0 boots original 0x80000 LE startup,
0x400000 big-endian Emu68 native JIT + original PiStormAGA Kickstart and
Workbench. v1.31 R/B framebuffer correction included. ARM core1 (PSCI
target affinity 0x100) runs bare-metal port of FRF Pi4 native xHCI and
HID host, addressed through Pi5 RP1 64-bit controller BAR and FDT
inbound dma-ranges. Actual USB HID reports go to a non-cacheable 4KB
cross-core FIFO then original JOY0DAT/CIAA/POTGOR mouse handlers.
No synthetic pointer events. Both independent Pi5 RP1 xHCI controllers
and root ports are scanned read-only, preferring a physically connected mouse.
The USB path is fail-closed. The Amiga JIT executes regardless of USB
initialization success. HUD HST 0x10-0x23 means worker launch/stage;
HST 3 means real mouse enumerated. E1-E9 and 70/71 are explicit errors.

FULL HOST TESTS PASS; AArch64 native kernel linked and BE Kickstart QEMU
regressions PASS. This does not demonstrate physical Pi5 mouse operation.
The earlier v1.29 version is known to boot SysInfo and Amiga environment.

DO NOT INSTALL to currently inserted SD: this is Pi4 R138 116.5GB card,
NOT original Pi5 test card. Original Pi5 MBR SHA256 starts 29e822f8,
Pi5 FAT32 1.0GB and contains [pi5], v129 kernel, private initramfs,
and prior experimental v135 kernel. Another Pi4 card has 1.1GB FAT32
and no [pi5]. The FAT UUID EMU68/FEE6-7C20 alone is NOT unique.

When the correct Pi5 card arrives:
Back up full existing config/kernel. Add new v137 kernel as separate file.
Set ONLY [pi5] kernel=frf-pi5-emu68-sysinfo-v137-native-pi4-usb.img
and kernel_address=0x00080000. Remove Pi5-specific cmdline-v135 override
so original global cmdline.txt with frf_virtual_aga=1 is used.
Preserve original private initramfs at 0x01000000, Pi3/Pi4 config and
all Amiga RDB partitions untouched. Verify SHA and safely eject.
Rollback: original [pi5] kernel=frf-pi5-emu68-sysinfo-v129-palette-rp1-discovery.img
kernel_address=0x00080000 and original global cmdline.txt.

GPIO45 fan NOT added to this v137 candidate while prioritizing native
mouse with Workbench. Pi5 RP1 PCIe link may not be initialized by firmware;
USB worker checks live link and parks on failure, preserving Workbench.
Further RP1 PCIe bring-up may be needed after real hardware diagnostics.

Private owner test. Original EMU68/PiStormAGA and Pi4 FRF licenses apply.
Do not redistribute combined image publicly without license review.
