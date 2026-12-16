# EMU68AGA Pi 5 — P106 EXPERIMENTAL (17 December 2026)

**Experimental pre-release, not a stable release or hardware-certified build.**

Pi 5 native bare-metal Emu68 + StormAGA development firmware for the
Raspberry Pi 5 / PiStorm AGA system. Intended for test cards and users who
can preserve a known-working P102 boot kernel for immediate rollback.

## User reports / actual hardware status
- Wi-Fi connectivity works in the AmigaOS environment using **WiFiPi**.
  WiFiPi itself is separate software and is NOT included in this ARM image.
- USB keyboard and mouse were confirmed working with **P102**.
- **P105**: when a joypad receiver synchronised, the mouse stopped working.
- **P106**: separate HID mouse/gamepad report handling and bounded fair polling
  are implemented and tested offline; the new behaviour has **NOT yet been
  confirmed on real Pi 5 hardware**.
- Gamepad-to-Amiga joystick input remains **experimental and likely NOT working**.
- Hubs, Bluetooth controllers, and extended network hardware unsupported or
  not yet hardware-certified in this build.
- WiFiPi network tests are not proof of a new native Ethernet driver.

## P106 software changes
- Reuse P102's proven xHCI host binaries (instead of the regressed P103 host).
- Prevent the same HID gamepad interface from also being treated as a mouse;
  process controller completions fairly on the two RP1 hosts.
- Correct native AGA PAL aspect on the 720x576 VideoCore plane mapped to a
  1280x720 HDMI output; remove prior forced Fill-mode default.
- Fix AGAStorm 1.125 scale mode value truncation (modes 0-7).
- Partial AGAStorm video OSD: Ctrl+Left Alt+F12 reserved for that menu;
  Left Alt+Left Shift+F12 for ARM diagnostics. Scanlines, size, look, scale,
  brightness can be adjusted. Original full 1.125 OSD is NOT implemented.
- Pixel geometry/scanlines, keyboard hotkey routing and isolated P89 HID
  gamepad parsing passed *offline* tests. They are NOT physical certification.

## Known limitations
- New Pi 5 gamepad USB path may still conflict with a mouse on the receiver
  and/or fail to deliver signals to the Amiga joystick registers.
- Amiga-side Picasso96 **VideoCore5.card** and the matching monitor/mode
  database are NOT bundled; a CaffeineOS installation can show UAEGFX
  modes if its AmigaOS monitor selection still loads UAEGFX instead.
- P106 real Pi 5 native aspect, RTG switching and OSD menu require testing.
- Last physical keyboard/mouse working rollback: P102.
- Exact HDMI target 1280x720p50; physical video mode unverified for P106.

## Download / installation
1. Download the P106 Emu68 image and the matching corresponding-source archive.
2. Preserve your current Pi 5 FAT boot config and prior P102 image.
3. Copy the P106 image to the **Pi 5 FAT boot partition** and set the
   **[pi5] kernel=** field in config.txt to the new image filename.
4. Do **not** overwrite AmigaOS, Kickstart, RDB partitions, shared drives, or
   existing working rollback files. USB, native AGA and RTG need physical tests.
5. For P102 rollback, restore the original P102 kernel= selection.

This release contains no commercial Kickstart ROM, AmigaOS installation,
games, WHDLoad slaves, or SD-card disk image.

## Open-source licences / complete corresponding source
- Combined AGA-PiStorm/UAE chipset firmware: **GPL-2.0-only**.
- Original/modified Emu68 components: **MPL-2.0** with the project's
  documented GPL/MPL secondary-licence combination.
- Capstone BSD-style; libdeflate MIT; tiny-stl MPL-2.0; local adaptations
  preserve their original SPDX/copyright notices.
- **EMU68AGA_PI5_P106_CORRESPONDING_SOURCE_20261217.tar.gz** accompanies the
  binary, with original source files, chipset/USB donors, build provenance,
  licences and UAE/WinUAE credits. You must keep the source available to
  recipients when redistributing the binary.
- An off-site clean-room build from a fresh checkout has not been verified.
  Some original build scripts contain local paths requiring relocation.

All binary/source SHA256 checksums are included in P106_SHA256SUMS.txt.

**No warranty; not recommended for production boot media.**
