# FRF EMU68AGA Pi5 v0.63 SAFE — 2026-11-09

## Stage-9 crash reproduced and corrected
User photo from v0.62: 10 seconds until stage-9 early EL1 exception.
ESR 0x96000021 (alignment fault); FAR 0x0000000100000407; ELR 0x0000000000082200.
ELR maps to LE `pi5_hw_main+0x12c0: LDR W7,[X27,W22,UXTW #2]`, which reads the stack-site table during SD logging.
LE caller x25 held table pointer, BE JIT overwrote x25=0xFFFFFFFF, and LE computes X27=X25+0x408 -> FAR 0x100000407.
Production `le_be_kick_bridge_v06.S` only preserved x19/x20/x21, violating AAPCS64 since BE EMU68 guest JIT actively assigns x19..x29 to guest fixed registers.
Fixed source: `dev_sdlog/le_be_kick_bridge_v63.S`, saves/restores x19-x30 and q8-q15 on 224-byte 16-aligned stack frame, with LE/BE endian flip and original guest code unchanged.
QEMU proof: `dev_sdlog/buildfix/test_bridge_v63_qemu` PASS for clobber of x20..x29 and q8..q15; negative control original `test_bridge_v62_broken_qemu` fails exactly x22..x29 and q8..q15.
BE JIT remains fixed A7 from v0.62 (flags -fomit-frame-pointer -fno-optimize-sibling-calls; QEMU real ROM 79-dispatch probe passes). Exact BE SHA8 A1A9F003.

## SD controller safety
Original v0.62 `FRFTRACE.BIN` after failed hardware boot contained 0 valid records.
The original 8KiB Amiga RDB header backed up before v0.62 (SHA ebd725...) was later observed replaced with non-RDB binary data (SHA d4c3e0...). The damaged bytes were preserved as `PI5_CARD_BACKUPS/EMU68_PI5_V62_RDB_HEAD_AFTER_BOOT_20261109.bin`.
Before the guarded recovery script wrote, the original RDB header was already back in place (the script reported `RDB_ALREADY_RESTORED`). Subsequent repeated reads show the original SHA ebd725... and valid RDSK checksum. Cause of the transient replacement is not confirmed. Other sectors beyond first 8KiB were not compared to pre-boot backups.
Do not claim hardware SD log writes are safe. **v0.63 SAFE unlinks every SDHCI driver/writer**, substituting `dev_sdlog/pi5_sdlog_hardlock_v63.c`; HDMI and UART diagnostics remain, `FRFTRACE.BIN` remains allocated but cannot receive on-device records in this build.

## Installed Pi5 card
Card `/dev/sdf` at install, 116.5GiB USB Generic Mass-Storage, FAT1 start 63 size 2097152 sectors, 0x76 Amiga partition /dev/sdf2 start 2097215. Do not select by UUID alone; duplicate cards may exist.
Pi5 boot selection `frf-pi5-emu68-sysinfo-v63-safe.img`, 10,661,888 bytes.
Kernel SHA256 `b8d4c0376f29d96df05ccab49c1a11244928cfd25f95b75f824a8190f3246eef`, read back from actual FAT32 with byte-for-byte cmp PASS.
Whole boot-partition SHA256 `d29e18a008b0c14c4013e00f5b407fded6e45ea633f46929f40c9a57088123bf`, confirmed after 64 guarded 16MiB segments and separate physical SHA256.
MBR SHA `29e822f8c48067c1d640212a9294b7748147ae15136dbfb3f9c5738ee1fe01e7`, unchanged.
Amiga RDB first 8KiB SHA `ebd725aa479d6ce9581c226943acb7b5bb8dc75ac6f4f2cb9a54439df9d3d9ee`, matching baseline at final check.
Original Pi3 `kernel8.img`, v61 and v62 Pi5 rollback binaries, firmware fallback, private Kickstart/SysInfo media preserved.
Read-only fsck.fat validates filesystem; minor inherited backup-boot sector dirty flag byte 65 difference remains.
Card left unmounted.

## Backups / sources
Backups: `/media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/`
Original v61 boot partition `EMU68_PI5_V61_BOOTPART_BEFORE_SDLOG_20261109.img` and original MBR backup retained.
v62 rollback boot image `EMU68_PI5_V62_FIXED_A7_SDLOG_READY_20261109.img`.
v63 SAFE verified boot partition `EMU68_PI5_V63_BRIDGE_SAFE_NO_SD_WRITES_READY_20261109.img`.
Current source: `~/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate/dev_sdlog/`.
Builds `dev_sdlog/buildfix/emu68_pi5_v063_bridge_safe.elf`, `frf-pi5-emu68-sysinfo-v63-safe.img`.

## Next action
Boot v0.63 SAFE in Pi5 to verify host-stage-9 alignment exception is eliminated. User may see a separate BE/68K fault; inspect actual HDMI/UART report. Do not claim full SysInfo/USB mouse verified. Before enabling SD logging ever again, establish BCM2712 physical SDHCI card selection/LBA mapping using write-protected mock or disposable card, and preserve full Amiga partition backup if possible.
