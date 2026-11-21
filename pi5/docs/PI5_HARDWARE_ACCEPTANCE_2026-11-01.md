# Pi5 physical hardware acceptance — 2026-11-01

## Result reported from the real Raspberry Pi 5

User tested the isolated `FRF_PI5_HDMI_STAGE_DEBUG_v0.5.zip`
via boot FAT32 partition UUID `54C5-87DF` on the Raspberry Pi 5.

**Observed:** The screen reached **STEP 9**, printed the final
`KICKSTART AND AGA NOT CONNECTED` message, and all preceding stages
reported passing. The user explicitly confirmed STEP 9 in chat.

**Acceptance status: PASS (user-observed on physical hardware)**

This directly supports, for the diagnostic binary only:

- Bare-metal ARM64 kernel boot and framebuffer output through Pi5 firmware.
- Successful transition into EL1 and creation/activation of the diagnostic
  stage-1 MMU mappings, with continued HDMI output.
- RW/NX and RO/X VA aliases for a 16KiB JIT arena.
- First native AArch64 test: emit, synchronize and execute
  `movz w0,#0x1234 ; ret`; return value matched `0x1234`.
- Modify generated code at the writer alias to return `0x5678`;
  synchronize and execute again; value matched `0x5678`.
- Final programmed STEP 9 code path completed.

The source checkout at `pi5-dev` and the user's SD-card diagnostic
were isolated from Pi3/Pi4 development. This record is based on a user's
direct physical screen report; no UART trace, screenshot, hardware
register dump or independent external measurement was captured.

## What this proves / does not prove

It verifies the early **LE** ARM64 MMU/native executable-code path of
the Pi5 diagnostic. It does NOT verify execution of genuine Emu68
translated 68K instructions on the real Pi5, full Kickstart bootstrap,
Amiga bus/MMIO timing, 68K exception handling, real storage access,
interrupts, audio or AGA video.

The genuine AGA 1.119 Emu68 JIT is still BE AArch64 and tested in
QEMU only. Endianness/ABI integration into a freestanding kernel is
the next major technical gate.

## ROM data available without touching the inserted SD card

The verified external backup contains a **user-owned** 1MiB ROM at
`/media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/PI4_54C5-87DF_PRE_PI5_2026-11-01/original_boot/kick31.rom`.

The read-only Pi5 ROM probe verified:
- File size 1,048,576 bytes.
- E0 extension: offset 0, header `0x11144EF9`, entry `0x00F80002`.
- F8 Kickstart: offset `0x80000`, header `0x11144EF9`,
  entry `0x00F800D2`.
- SHA-256 `62a2c04bd94933aff43f5b5c00279ed05643663ebccaf61fe40c176497375833`.

The copyrighted ROM remains outside the Git checkout and is not
packaged with or copied into any new Pi5 firmware artifact.

## Next acceptance gates

1. Integrate user ROM loading with an actual Pi5 storage block driver
   (or test the 68K ROM mapper in RAM under QEMU first).
2. Connect banked E0/F8 read mappings, cold-boot ROM overlay and AGA
   chipset MMIO callbacks to the **real Emu68** 68K execution runtime.
3. Bring up a BE AArch64 execution environment or proven endian bridge
   compatible with the Emu68 JIT, without breaking LE HDMI/UI code.
4. Run a self-contained 68K bootstrap/exception/ROM-entry test, then
   enable controlled Kickstart execution with visible checkpoints.
5. Actual Kickstart bootstrap, 68K memory and chipset hardware QA.

Do not claim Kickstart boots until physical Pi5 evidence shows it.
