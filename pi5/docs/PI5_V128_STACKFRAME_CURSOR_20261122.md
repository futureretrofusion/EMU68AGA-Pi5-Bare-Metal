# EMU68AGA Pi 5 v1.28 — 680x0 stack frames and cursor palette telemetry

**22 November 2026 — native bare-metal Pi 5 hardware-test candidate. Real Pi 5 v1.28 boot not yet tested.**

## Confirmed v1.27 hardware progress

The Pi 5 displayed an actual AmigaDOS window, Amiga ROM Operating System and Libraries copyright text, and a startup/distribution window. The native Emu68 JIT reached **135 completed AGA frames**, versus 10 on v1.26. SysInfo still did not launch.

The subsequent v1.27 on-screen failure is NOT the previous ARM64 FPU branch fault.

- JIT exit **6** = Pi5's first-invalid-BSR-frame safety guard.
- BE live error **99** = 0x63 assigned to JIT exit 6.
- Guest PC **$00F81A72** = a genuine Kickstart helper reached through multiple legitimate BSR/JSR callers.
- The screenshot's BAD RX TARGET/GUEST/SITE are stale from the separate JIT exit 7 path and should not be treated as the cause.
- The v1.27 fatal display did not print its already-captured frame-stage, actual stack address, return word and BSR call SP until *after* noreturn fail(), so critical evidence was invisible.

## Root-cause candidate and correction

The old Pi5 debug function `pi5_guest_stack_u32_mapped_v84` rejects any guest address with bit1 set, treating `A7&3 !=0` as an invalid 680x0 return frame. Real Motorola 680x0 longword returns need 16-bit alignment: A7 mod4 = 2 is legal. An otherwise genuine even-aligned return address at `A7=$080032FA` was falsely labelled unmapped by the old diagnostic checker.

- New `pi5_guest_stack_v128.h` maps word-aligned 4-byte return slots safely across real 2 MiB Chip RAM and 128/192/256/320 MiB Fast RAM.
- It explicitly assembles BE longwords from individual bytes where the effective A7 is 2 mod4. No potentially unaligned native A64 LDR is issued. This read is diagnostic-only and never changes 680x0 registers, guest RAM, or return address.
- `ExecutionLoop_pi5_v128.c` uses the new helper **only for the v75/v85 ROM helper return-frame guard**. It still stops on genuine invalid stack, unmapped memory, odd/zero/FFFFFFFF returns. It does not fake or rewrite guest addresses or disable the checker.
- On a failed frame, `le_main_v128.c` now prints frame stage, expected SP, actual SP, actual BE return word, and historical BSR SP/count at the TOP of the first fatal screen, before the noreturn fail().

This correction is source-supported. Whether the v1.27 hardware exit 6 was due to A7 mod4=2 remains **unproven** until a physical Pi 5 v1.28 test.

## Cursor: stock Workbench pointer must be red

Hardware mouse cursor is AGA sprite 0; original AmigaOS sets its own palette through COLOR17–COLOR19 (and potentially BPLCON4 on AGA). The user reports the current cursor has the wrong colour, and expects classic **red**.

I inspected the original AGA-Storm 1.122 core. Its sprite0 palette lookup uses COLOR17–COLOR19 under default BPLCON4=$0011, and the Pi5 LE HDMI bridge reads the 24-bit BE framebuffer pixels in the correct RGB channel order. There is presently **no evidence that a global R/B swap is the bug**.

A new host test writes genuine 12-bit RGB red/black/cream palette values through the original `aga_write` path, verifies `aga_peek_color` for COLOR17–19, tests AGA BPLCON3 LOCT nibble updates, and proves the palette can change under guest writes. All **11 colour tests pass**.

The real Pi5 now displays live:
- `C17`, `C18`, `C19` in its HDMI diagnostic HUD, from `aga_peek_color(live_aga.core,17/18/19)`.
- The fatal BE->LE report carries original RGB values COLOR17–19 and combined BPLCON3/BPLCON4 into previously unused report slots; first failure display prints them.

**We have not hardcoded or forced sprite0 red**. Correcting a live palette write, AGA bank selection or sprite-colour lookup requires actual physical values from next test, so as not to break other Amiga games or user-selected pointer preferences. The red cursor is not yet hardware verified.

## Software verification on Studio-Main

```
cd pi5/emu68gate
make -f Makefile.v128 -j4 all host-test
```

All passed:
- Genuine 680x0 even-aligned stack tests **45/45**.
- AGA-Storm 1.122 COLOR17–19 red pointer palette tests **11/11**.
- Original Kickstart F81666 native FMOVEM eight NaN stores and RA X4 ABI fix.
- Original Kickstart F80272 ROM-bus write and native A64 decoder.
- Donor TLSF allocator **8,192** native JIT translation units.
- PAL VHPOSR beam timing and original Kickstart memory probe.
- CIA, Paula/DMA, DSKBYTR, CLXDAT and prior tests.
- BE/LE image links original native EMU68 and AGA 1.122, with BE payload embedded at 0x380000.

Real Pi 5 v1.28 boot and SysInfo remain unverified.

## Safe installation and next hardware observations

Boot image: `frf-pi5-emu68-sysinfo-v128-stackframe-cursorprobe.img`.

After inserting the **Pi5 SD card** in Studio-Main, confirm BOTH its EMU68 FAT UUID FEE6-7C20 and `[pi5]` active boot selection. Back up v1.27 config+kernel before copying the new IMG to the FAT boot partition and updating **only** `[pi5]`. Do not touch the Amiga RDB partition or private Kickstart/SysInfo media. Keep Pi3/Pi4 sections unchanged, verify checksum, sync and power off SD reader.

Next real Pi5 test should report:
1. Does v1.28 reach AmigaDOS and advance beyond the previous JIT exit6 at $F81A72?
2. If not, capture first fatal screen with `FRAME STAGE`, `FRAME ACTUAL SP`, `FRAME RET WORD` (the exact source of remaining invalidity).
3. Check cursor screenshot plus live HUD `C17/C18/C19` values. If palette contains red but pointer is not red, investigate sprite pixel index, AGA BPLCON4 and overlay. If red is missing, trace original 68K COLOR17–19 MMIO/Copper writes. Do not globally swap RGB channels.
4. Check SysInfo launch and native JIT, AGA frame rate, mouse input and disk handoff. **Do not claim full Pi5 boot until verified on physical hardware.**

Private source: https://github.com/futureretrofusion/EMU68AGA-Pi5-Bare-Metal
