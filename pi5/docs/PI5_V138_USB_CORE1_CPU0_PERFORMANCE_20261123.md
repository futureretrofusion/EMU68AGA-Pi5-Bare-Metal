# v1.38 — Native USB remains on ARM core 1; reducing ARM0 JIT overhead

EMU68AGA PI5 v1.38 DIRECT NATIVE PI4 RP1 USB — SOURCE / BUILD CHECKED
Original EMU68 native BE JIT on core0 at 0x00400000, original LE
firmware boot at 0x00080000. USB/xHCI/HID runs on separate ARM core1.
Physical USB mouse remains UNCONFIRMED from v1.37 field test.

v1.38 reduces excess core0 activity:
- ARM core0 checks cross-core noncacheable USB FIFO cursor 1 per
  4 idle JIT slices (75% fewer idle polls), then drains every slice
  until queue is empty. A detected physical USB HID mouse continues
  sending real signed dx/dy and buttons through original JOY0DAT/CIAA.
- Onscreen diagnostic redraw every 64 JIT slices, not every 16.
  Real AGA frame renderer unchanged; full error/HST/USB values remain.
- Detailed forensic refresh every 4096 slices, not 1024.
- No change to Circle launcher (none), Amiga JIT, AGA chipset,
  native USB core1, FDT, PCIe, DMA or firmware initramfs.
- No change to v1.37 previously installed on Pi5 SD.

Results: Pi5 v1.38 compiled and linked, native BE JIT
original Kickstart/AGA/68K mouse input and Pi4-to-Pi5
xHCI/FDT/DMA/dual USB host tests all pass.
CPU speed improvement has NOT been measured on actual Pi5.
If physical mouse still fails, the v1.37 on-screen HST field must
identify whether FDT, PSCI CPU1, RP1 PCIe, or xHCI enumeration fails.
Do NOT assume CPU1 is executing merely because core1 support is linked.

IMPORTANT: This image is NOT currently installed on SD. Do not overwrite
the successful v1.37 Amiga boot until test results and HST are collected.
The card was safely ejected after v1.37 installation.
To later test v1.38, copy it as a new FAT32 file and update ONLY [pi5]
kernel=...; retain original v1.29 and v1.37 images and private initrd.
Keep external Pi4, Amiga RDB, Kickstart and proprietary media untouched.
Private owner test subject to original Emu68/PiStormAGA licenses.


Kernel SHA256 (private local only, not published): ce60a1cbcfbd58ee199b344a7ff352ccae31b28efb63ce9014ccd91c24640a14
