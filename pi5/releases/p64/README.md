# P64 – private Pi 5 hardware candidate (14 December 2026)

**Status:** Installed on the Pi 5 SD card. Physical P64 performance and WHDLoad
launch remain unverified. This is NOT a public release.

**Installed kernel:** \`emu68-pi5-p64-async-rtg-native-TEST.img\`  
**SHA-256:** \`3155646d8f8706f6320d3c1ea33aafc20704ba4ad85fbbf66e653f8558c65817\`

## Physical baseline

P62 boots CaffeineOS RTG and shows native SysInfo at ~5,421 MIPS.
Keyboard works. Picasso96 1366x768 scales into firmware 1920x1080.
Workbench text and mouse redraw can take seconds; WHDLoad loading window
appears but does not proceed into the game.

## P64 display changes

- \`emu68/src/stormaga/frf_pi5_p64_rtg_async.h\` – bounded compositor.
- \`emu68/src/stormaga/stormaga_hdmi_pi5.c\` – screen ownership/presentation.
- \`emu68/src/stormaga/ps_stormaga_protocol.c\` – CPU2 scheduler video slices.

P64 renders RTG and post-Workbench native frames a small piece at a time
between 15,600 PAL scanlines/sec, giving chipset work priority.
It coalesces P96 list swaps; preserves Pi 5's P57 USB worker/JIT and
original pre-desktop Kickstart renderer. The single-page firmware
framebuffer is retained; P63 double-page experiments are NOT included.

## Build from the snapshot

Build from \`emu68\` using AArch64 big-endian GNU cross tools:

\`\`\`sh
cmake -S . -B build-p64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/aarch64-linux-gnu.cmake \
  -DCMAKE_BUILD_TYPE=Release -DTARGET=bcm2712 -DVARIANT=stormaga \
  -DFRF_PI5_PI4_BOOT_PARITY=ON -DFRF_PI5_PI4_RTG_BACKEND=ON \
  -DFRF_PI5_P40_DIAG=ON -DFRF_PI5_P43_USB_DIAG=ON -DFRF_PI5_P44_RTG=ON
cmake --build build-p64 -j4
\`\`\`

Sibling folders contain original chipset source, the emu68gate USB/CIA
development headers, and the tested AGA adapter static library. The exact 110620-byte dual RP1 USB worker is
included under \`emu68/src/stormaga/usb/\`. This source snapshot has
relocatable paths to both and does not depend on personal Downloads.

Capstone public headers are included because src/disasm.c needs them even
when ENABLE_DISASM=OFF; the optional 107MB implementation is not vendored.
The bundled third-party libdeflate and tiny-stl remain under external.
This fork has GPL-2.0-only, MIT, MPL-2.0 and other component licences.

## Validation and status

\`validation/\` includes host pixel-reference tests: four P96 pixel
orders, palette indexed, cursor move/remove and screen-edge clipping,
partial-frame cancellation and native AGA scaling. ARM64 image built.
P64 still needs real hardware verification of RTG speed, WHDLoad
launch, and tearing. Physical tearing/sharpness are not yet resolved.

An exact readback-verified P64 kernel test image is in \`artifacts/\`.
P62 is preserved as the SD-card rollback. Pi3/Pi4 and RDB are untouched.

## Source reproduction check (14 December 2026)

A clean out-of-tree AArch64 big-endian rebuild from this source snapshot
completed successfully using the documented CMake configuration. The
linker scripts are bundled under emu68/scripts/; both required USB/CIA
headers are bundled under emu68gate/. The static bridge archive here is
the exact P53 library used in the original P64 kernel build (SHA-256
aec12abff5fdbd3953db1c72263c86b18396d74c264caf7ad0b03400ecd60427).

The resulting 5,189,664-byte binary is not bit-identical to the installed
P64 image: comparison found 67 different bytes clustered in three small
regions (offsets 122-128, 704-723, and 4,350,368-4,350,408).
The archived image in artifacts/ is the EXACT SD-verified P64 kernel;
do not substitute the rebuilt image as a hardware-tested release without
a separate physical test. The independent rebuild is a SOURCE COMPLETENESS
check, not a claim of physical Pi 5 functionality.
