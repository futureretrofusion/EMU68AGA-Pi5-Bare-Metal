# Pi 5 port map

| Existing module | Pi 5 strategy | State |
|---|---|---|
| core/src/* | Reuse portable chipset simulation, verify host tests | Copied |
| arm/emu68-aga.patch | Audit revision against latest Emu68 before rebase | Unmodified |
| arm/aga_glue.c | Separate chipset from PiStorm bus traps | Not ported |
| arm/aga_hvs.c | Replace Pi 3/4 HVS dependencies | Not ported |
| arm/aga_audio.c | Retain mixer, replace board audio backend | Not ported |
| arm/aga_rgbout.c | Physical Amiga RGB-specific, exclude on standalone Pi5 | Not included in target |
| Storage/USB | New BCM2712/RP1 PCIe/xHCI drivers | Not implemented |

Do not advertise Pi 5 readiness based on host tests alone.
