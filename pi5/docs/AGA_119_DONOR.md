# AGA 1.119 donor provenance and integration

Source archive found locally inside
`/home/fff2025/Downloads/AGA-Pistorm_universal_v1.119.7z`:
`Source/AGA-PISTORM-1.119-src.zip`.

SHA-256 of extracted ZIP:
`3115b2458e83722595e523ae00931c731a3a0640f4d8774e01c66f3ae64d8e02`.

Full extracted donor is in ignored `.donors/aga119/AGA-PISTORM`,
so it remains available for review but not tracked in Git.

The new portable chipset `core/` was copied from donor 1.119
and passed native and AArch64 compile tests; one GCC15 fall-through
comment was amended. The old `arm/` PiStorm hardware dependencies
were not replaced.

1.119 adds substantial changes to AGA playfield, sprites, audio,
copper, blitter, floppy code, and color/tone support. It also contains
new HDMI, V3D, BLEP, crop, EDID, sync and related Arm modules. Those
board-specific additions are **NOT** Pi5 drivers and are not linked.

Because FRF's physical HAM6, PROGRAM/RUN, AGS2 and RTG handoff behavior
must remain preserved, no blanket import of donor arm glue is permitted.

Linux smoke tests do not prove game compatibility or Pi5 boot.
