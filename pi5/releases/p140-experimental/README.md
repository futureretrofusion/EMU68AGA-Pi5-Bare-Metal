# EMU68AGA 1.129-Pi5 P140 — source (experimental)

| Folder | What it is |
|---|---|
| `emu68/` | Our modified Emu68 26.0 with the Pi 5 parts, `src/stormaga` being ours. `external/` holds upstream submodules, see `.gitmodules` |
| `adapter/` | `playfield.c` and `custom.c` of the AGA-Storm core as used in this build |
| `chipset/` | AGA-Storm core, bridge and Pi 5 adapter, unchanged since P131 |
| `usb-worker/` | The little-endian USB program for CPU1, unchanged since P129, and `P127_LE_USB.bin` built from it |
| `usbmass-device/` | Source of `usbmass.device` 0.8 |
| `build/` | The build script as used. Paths are for the author's PC and need adjusting |

Left out: the PiStorm firmware files of Emu68. This build is for a Pi without a PiStorm and does not use them.
A build from a fresh checkout has not been tested.

Emu68 is MPL-2.0, AGA-Storm and the files marked so are GPL-2.0. Notices are kept in each file.
