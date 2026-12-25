# EMU68AGA Pi 5 - P131 (25 December 2026), experimental

Native bare-metal Emu68 + AGA-STORM firmware for the Raspberry Pi 5. Test build, not a stable release.

## Status
| Part | State |
|---|---|
| USB stack (P127 to P129) | Reported working on a real Pi 5 by the project owner, 25 December 2026 (P129) |
| USB 3 hubs, USB MIDI, USB drives | Tested in QEMU only, or not separately confirmed on hardware |
| AGA picture at full screen resolution (P130) | Tested on a PC only, not yet confirmed on hardware |
| Boot screen data boxes (P131) | Layout tested on a PC only, not yet confirmed on hardware |
| Lionheart / Jesus on E's fixes (P128) | Same playfield code as the H6 build, not yet confirmed on Pi 5 |

## What is new since P106
- **USB:** new xHCI host on CPU1 for both RP1 controllers. Hubs and hubs behind hubs, plug and unplug at any time,
  keyboards, mice with wheel (NewMouse key codes), two gamepads, USB MIDI on the Amiga serial port,
  and Bulk-Only USB drives through the FRUM Zorro II board. Drives are writable.
- **One owner for USB:** the kernel no longer publishes `/emu68/bcm2712-xhci`, so an Amiga-side xhci.device or
  Neptune / Poseidon in a ROM cannot take the same controllers.
- **Chipset:** per-plane modulo, mid-line DDFSTOP, CIA interrupt level, DIW change on its own line.
- **Stale code:** 68k code in chip RAM is always read from chip RAM.
- **Picture:** drawn by CPU3 at the display's own resolution with AGA-STORM's Pi 3/4 sizing, looks, scanlines and mask.
- **Boot screen:** data boxes on the right, as on the Pi 3 and Pi 4.

## Not in yet
Choosing the HDMI mode, HDMI sync, the Position and Crop screens, woven interlace.

## Folders
- `emu68/` complete modified Emu68 source. `external/` holds upstream submodules, see `.gitmodules`.
- `usb-worker/` the little-endian CPU1 USB program and its bench. `usb-worker/deps/` headers, linker script and small sources it links.
- `chipset/` AGA-STORM core, bridge and Pi 5 adapter. `playfield_h6_r76.c` replaces `chipset122/core/src/playfield.c`,
  `bridge_p68.c` replaces `chipset119/bridge.c` in this build.
- `build/` the build scripts as used. Paths are written for the author's PC (`/home/user/...`) and need adjusting;
  a build from a fresh checkout has not been tested.

No Kickstart ROM, AmigaOS files, games or VideoCore5.card are included.
SHA-256 of the kernel built from this source: `05c9bfd7bf869bb822197690ad257386e2d0305d94373eeec72f02b75b6d4039`

Licences: Emu68 is MPL-2.0. AGA-STORM and the files marked so are GPL-2.0. Notices are kept in each file.
