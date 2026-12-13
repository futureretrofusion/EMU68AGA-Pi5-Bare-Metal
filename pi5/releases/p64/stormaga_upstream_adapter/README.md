# EMU68 Pi 5 + StormAGA + RP1 USB — upstream-first integration

Created 2026-12-06 on Studio-Main. Engineering integration stage; **not** a tested Pi 5 boot kernel.

## Mandatory baseline

- Pi5 upstream BCM2712 Emu68 Git commit `102f057`:
  `/home/fff2025/Downloads/EMU68_PI5_UPSTREAM_ISSUE28_20261205/`
  A 4.6MB baseline `build-bcm2712-none/Emu68.img` already cross-built.
- Keep upstream CPU, native JIT, register allocator, exceptions, cache, MMU and Fast RAM allocation.
- StormAGA source remains original `../chipset119/bridge.c` and `../chipset122/core/src/*.c`.
- RP1 xHCI mouse/keyboard byte SPSC producer is already in
  `../emu68gate/usb_pi4_native_v137/pi5_usb_native_core1_v221.c`.
- **Do not use** the reduced standalone Pi5 gate's `pi5_ram_fdt_v82.c` allocator
  (128–320MiB limit) as an upstream Emu68 memory manager.
- No PiStorm CPLD/FPGA physical bus on standalone EMU68AGA; board bus must be virtual.

## Implemented / tested here

`stormaga_pi5_bus.c/.h`
- Direct big-endian Chip RAM byte/word/long reads/writes into the same
  backing that the original AGA core uses. Upstream MMU can map this RAM directly.
- Real AGA `aga_read/aga_write` custom register handling through
  the original `pi5_aga119_custom_read/write` bridge.
- Narrow real CIA-B disk-control and CIA-A disk status access through
  the original trap bridge; unsupported CIA timers explicitly report unhandled.
- Lines/frames/IPL and raw boot mouse input routed into original chipset core.

`stormaga_pi5_usb_ingress.c/.h`
- Consumes the EXISTING LE RP1 SPSC mouse report bytes at PA `0x02600000`;
  does not create fake mouse movement.
- Converts real reports to original StormAGA quadrature/Joy0Dat.
- Reads the existing boot keyboard SPSC raw-key stream with a
  CIA-handshake-aware callback; never advances tail until accepted.
  A real CIA serial/interrupt sink must still be wired in the final firmware.

All three linked host tests PASS against **real, unmodified StormAGA sources**:
`test_stormaga_pi5_bus`,
`test_stormaga_pi5_usb_ring`,
`test_stormaga_pi5_usb_keyboard`.
The two runtime sources compile to AArch64 **big-endian** relocatable objects.

## Required *next* integration (NOT completed)

1. Add a `stormaga` variant to a separate upstream Emu68 checkout/worktree.
   Reuse `src/M68k_Translator.c`, `src/ExecutionLoop.c`,
   `src/aarch64/mmu.c`, `src/aarch64/start.c` exactly from upstream.
   Preserve all existing upstream Fast RAM mapping/limits.
2. Replace PiStorm's FPGA-backed `ps_read_8/16/32`,
   `ps_write_8/16/32` and exception bus service in the upstream
   vector path with the functions in `stormaga_pi5_bus`.
   Do **not** blindly forward ROM, FastRAM or unmapped addresses to chipset.
3. Back the lower 2 MiB guest Chip RAM mappings by StormAGA's chip buffer;
   map Kickstart and expansion boards using upstream MMU APIs.
   Provide authentic CIA A/B timer, serial keyboard and IPL/VBlank hooks
   through StormAGA rather than passing through a nonexistent physical A1200.
4. Bind the RP1 xHCI USB producer (LE) to the shared byte SPSC and BE
   consumers; preserve DMA ranges/coherency and the Pi5 fan fix.
   Keyboard CIA handshake sink and joysticks require verification.
5. Use the upstream BCM2712 SD/eMMC device and boot-ROM integration
   with an emulated Zorro/AutoConfig board; do not reuse the current broken
   8 MiB ROM experimental branch as proof of Workbench boot.
6. Build upstream Emu68+StormAGA into ONE Pi5 boot image. Gate release on
   actual Kickstart/SysInfo floppy boot, PFS3/RDB AGS_Drive boot, RW test,
   keyboard/mouse/gamepad, PAL frame timing and 2GiB FastRAM (when available).
   Verify USB DMA within its *own* safe pool and repeated cold boots.

No kernel installation, SD card writes or partition updates were performed by this module.

## Run tests

From the Studio host:

```sh
python3 /home/fff2025/.local/state/guardian-pc-bridge/workspace/check_stormaga_adapter.py
```

The original upstream checkout is unchanged.
