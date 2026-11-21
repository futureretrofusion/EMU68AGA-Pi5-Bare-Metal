# EMU68AGA Pi5 stage-9 BE abort, v0.63 screenshot — forensic work (2026-11-09)

## Confirmed Pi5 hardware observation
v0.63 SAFE boot did **not** repeat the v0.62 LE host alignment crash at ELR 0x82200.
Now failing from genuine BE EMU68 with:
- Guest live PC 0x00F80ED4; approximately 0x5000 guest insns, 5 slices, 3 frames.
- ESR_EL1 0x96000006 (EC=0x25, level-2 translation fault, read).
- FAR_EL1 0x0000000080000000.
- ELR_EL1 0x000000102004E800 (JIT RX alias, JIT displacement 0x4E800).
- TCR 0x0000000200803010, TTBR0 about 0x83D000.
- No evidence yet identifying the faulting A64 opcode or its base register.

## Original Kickstart code — exact mapping
Private media file includes a 4KiB FRF header, then E0 and F8 512KiB ROM banks. Guest F80ED4 corresponds to MEDIA file byte offset 0x81ED4 (NOT 0x80ED4).
At F80ED2: CMP.W (A4)+,D2. At F80ED4: DBEQ D0,F80ED2. D2 holds 0x4AFC resident-tag marker. Function enumerates memory ranges from a list, A0 reportedly 0x00C00428 in the screenshot, D4 is the current end.
If FAR 0x80000000 is from A4, it may be caused by a corrupted/unexpected range or earlier register corruption; that is not proven from the screenshot. DO NOT map 0x80000000 as RAM as a workaround.

## QEMU regression, exact original translation
Test file: dev_sdlog/kickstart_mainloop_scanner_v63_qemu.c
Run: make -f Makefile.test-rom-scanner-pi5real-v63-qemu test
Uses genuine Kickstart 3.1 ROM, actual Emu68 MainLoop, M68K_SaveContext/LoadContext, hardware-patched M68k_LINEF_safe.o, and a valid 512KiB slow-RAM scan range.
PASS: 1052 dispatches, 511 CMP.W (A4)+ comparisons, correct DBEQ loop, no A4 high pointer, returned PC F80EB8.
Does not exercise Pi5 native MMU or full 20K-instruction startup. So it rules out a generic scanner translator fault in the tested conditions, not all possible startup corruption.

## v0.64 forensic staging, NOT INSTALLED
Staged kernel path:
  ~/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate/dev_sdlog/buildfix/frf-pi5-emu68-sysinfo-v64-l1-forensic.img
Kernel SHA256: fc50573044834bff713dfda3457c6c2aea1cfa4feb69bf38f276b70457d4dd71
BE payload SHA256: 04ffd5ee78e375b9c730ff5ad53f6659ea29b604dc383aec065ce696ef5702f4
BE SHA8 04FFD5EE.
Ready FAT32 image (OFFLINE):
  /media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/EMU68_PI5_V64_FORensic_READONLY_READY_20261109.img
Full image SHA256: d85003dad656e1ac29ffcae9d83e60941a7d25c1f45881efde75af61c80e9259
Preserves v63 SAFE, v62, v61 rollback kernels, Pi3/4 kernel8.img, 1MiB private media, existing FRFTRACE.BIN allocation; FAT32 fsck -n passes.

Changes isolated to BE exception recovery and LE HDMI reporting:
- BE v64 fault handler captures original A0 slow-memory list first four words from physical 0x02400000 + (A0-0xC00000), strictly bound and word-aligned, into unused BE status buffer offsets [2592..2632], and captures actual L1[2] descriptor at 2640.
- LE v64 emits original fault-time x17(A4), x23(D4), x20(D1), x19(D0), decoded JIT ARM instruction, source register and value, ROM range list and L1[2] near FINAL visible lines before FAIL.
- Same fixed guest A7 MainLoop compiler flags; v63 AAPCS64 register-saving LE/BE bridge unchanged.
- SDHC driver REMOVED from linked kernel and replaced with hard fail-closed no-write stubs, to avoid any repeats of transient RDB header corruption.
- This is a forensic candidate, NOT claimed boot-tested or a working emulator.

## Card location and safety
At last check Studio-Main /dev/sdf showed '0B' media, i.e. card is currently in Pi5 and NOT accessible as readable media. No physical card was written in this v64 investigation.
The original v63 SAFE kernel remains on Pi5 card. When card is re-inserted, VERIFY by-id disk/116.5GiB/two partition layout/current config before any update; never trust UUID alone. Existing rollback raw partition images in PI5_CARD_BACKUPS.
Prior RDB first 8KiB SHA expected ebd725aa479d6ce9581c226943acb7b5bb8dc75ac6f4f2cb9a54439df9d3d9ee; MBR SHA 29e822f8c48067c1d640212a9294b7748147ae15136dbfb3f9c5738ee1fe01e7.
Actual on-device persistent SD logging remains disabled until physical controller write mapping can be verified on disposable media. Do not assert working SD logs.

## Required next evidence
On a v64 forensic screenshot inspect ROM SCAN A4 X17, ROM RANGE END D4, original memory list, ARM LOAD A64, ARM RN value and L1[2] descriptor, plus ESR/FAR/ELR. That differentiates a bogus range vs JIT register error vs corrupted page table. The current v63 photo lacks these fields. Do NOT blindly map 0x80000000.
