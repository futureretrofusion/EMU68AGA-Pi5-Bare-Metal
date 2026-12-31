# usbmass.device 0.8

Amiga-side driver for USB drives. The kernel owns the USB ports and offers drives through the FRUM Zorro II board (6D73/69).
Source as published in EMU68AGA-Pi4-Bare-Metal, tag `pi4-r139-pfs3-directscsi-usbmass-v08-test`. GPL-2.0-or-later.
Main file: `usbmass_multi_v08.device.c`. Built with m68k-amigaos-gcc.
The driver in the P131 release is byte-identical to the one in the Pi 4 R146 release
(SHA-256 `77bf52c9b166b99b969046773ac4c5a04d3e1c312bd5ad1d63e538bf93c16b02`).
Not yet confirmed with a real drive on a Pi 5.
