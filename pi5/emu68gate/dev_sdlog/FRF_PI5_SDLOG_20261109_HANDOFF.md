# FRF Pi5 EMU68AGA - SD card forensic checkpoint (2026-11-09)
Active medium at inspection: 116.5GiB? device /dev/sdf, by-id usb-Generic_Mass-Storage_20240418000000-0:0, boot UUID FEE6-7C20.
NO WRITES WERE MADE TO THE INSERTED CARD.
Actual v0.61 boot selector: [pi5] kernel=frf-pi5-emu68-sysinfo-v61.img, fallback kernel_2712.img.
Both files SHA256: a0e70550e61078c04e83e211787101d3da5219a49f5cecba27d1b86bd9109a98.
Disk MBR: /dev/sdf1 start 63 size 2,097,152 sectors; /dev/sdf2 start 2,097,215 size 247,447,552 sectors.
Boot FAT BPB claims 2,299,904 sectors, exceeding /dev/sdf1 by 202,752 sectors (99 MiB). fsck.fat -n on live device exits after seek beyond size.
MBR's 0x76 second partition extends beyond total card sectors (244,277,248). Linux truncates that partition, so it MUST NOT be resized blindly (could contain Amiga RDB and data).
FAT32 journal FRFTRACE.BIN is NOT PRESENT on actual card. Do not claim physical logging works.
Unmodified 1 GiB raw boot partition backup:
/media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/EMU68_PI5_V61_BOOTPART_BEFORE_SDLOG_20261109.img
SHA256: cf1144a2904b06e2f519a2ca2f44205b5a3c7c4914704cc8bfe581d9e25c27e7
Original 512-byte MBR backup:
/media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/EMU68_PI5_V61_MBR_BEFORE_SDLOG_20261109.bin
OFFLINE repaired boot image, after fixing both BPB size fields and running fsck.fat -a on a COPY:
 /media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/EMU68_PI5_V61_BOOTPART_OFFLINE_SIZE_REPAIR_TEST_20261109.img
This offline repaired image has a 1 MiB preallocated FRFTRACE.BIN and passes post-repair fsck read-only (except harmless backup-boot difference at byte 65).
FAT32 validation and journal host tests PASS against an exact MBR+repaired boot partition copy, including CRC, persistent sequence, FAT mirror mismatch and fragmentation rejection.
Source: ~/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate/dev_sdlog/
Actual Pi5 SDHCI hardware path remains unverified; active v0.61 disables SD logging.
A7 fix: GCC MainLoop compiled with -fomit-frame-pointer -fno-optimize-sibling-calls; negative QEMU v0.61 test reproduces bad A7 4 bytes high, corrected passes 79 actual native MainLoop context Save/Load dispatches.
BE fixed payload fingerprint SHA8 A1A9F003, isolated dev ELF:
dev_sdlog/buildfix/emu68_fp_sdlog_dev.elf
No new .img release and no SD writes performed.
RECOMMENDED NEXT: do not modify actual card until user explicitly approves a verified filesystem/partition recovery path and first physical SDHCI read/write validation; preserve Pi3/Pi4 and original Amiga RDB.
