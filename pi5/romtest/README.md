# Pi5 68K Kickstart ROM map scaffold (source only)

Built immediately after Pi5 HDMI stage diagnostic **STEP 9** was
reported on physical hardware on 2026-11-01.

`rommap.c/h` offers big-endian 8/16/32-bit 68K ROM reads without
host-endian assumptions. It supports either a 512K F8 Kickstart image or
a **1 MiB combined E0+F8** image:

- F8 primary: 0x00F80000–0x00FFFFFF.
- E0 extension: 0x00E00000–0x00E7FFFF (1MiB image only).
- Initial 68K low-memory reset ROM overlay: 0x00000000–0x0007FFFF
  reflects the primary F8 bank until disabled by chipset logic.
- All other addresses return unmapped; a 24-bit guest address bound is
  explicitly imposed. 32-bit expansion addresses belong to a future map.
- Accepts standard Kickstart ROM identification word and JMP header.
- Returns `0x11144EF9` as ROM ID+JMP, **not** a valid conventional
  stack pointer. Normal ROM boot requires chipset/CPU startup semantics.

Run synthetic tests without a ROM:
```sh
make -C pi5/romtest test
make -C pi5/romtest arm64
```
Inspect a user-owned ROM, read-only:
```sh
python3 pi5/romtest/rom_probe.py \
  /media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/PI4_54C5-87DF_PRE_PI5_2026-11-01/original_boot/kick31.rom
```

The ROM probe confirms the **two-header layout**, not the full firmware
checksum, execution semantics or compatibility with particular devices.
No ROM bytes are included in this source repository, compiled binary,
or any downloadable package.

**Unimplemented:** Pi5 SD/FAT32 block reader, Kickstart copy into RAM,
Emu68 execution backend on freestanding Pi5, AGA bus/MMIO reset overlay
control, exception bridge, valid 68K reset SP/runtime and any physical
Kickstart boot. The current Pi5 HDMI hardware test remains v0.5 and
is NOT changed by this host-only ROM mapping work.
