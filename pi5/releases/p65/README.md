# P65 Private Pi 5 candidate: WHDLoad handover and RTG refresh

Date: 14 December 2026. Status: NOT HARDWARE-TESTED. P64 remains the last
confirmed working SD-card boot. This is not a stable release.

Image: emu68-pi5-p65-handover-rtgrefresh-TEST.img
SHA256: b05325340999814ca59d7f909ab18672f450583c87754aaf12d7eb285a2b8a1e
Fallback: emu68-pi5-p64-async-rtg-native-TEST.img

Only three source files changed from P64:
- emu68/src/stormaga/stormaga_hdmi_pi5.c
- emu68/src/stormaga/frf_pi5_p64_rtg_async.h
- emu68/src/stormaga/frf_pi5_p65_display_owner.h (new)

Native handover uses an original VideoCore.card 28-byte SetSwitch command
as explicit HDMI ownership evidence. CPU0 publishes a coherent
generation-plus-owner 64-bit word. It permits a valid native claim before
a WHDLoad game renders bitplanes, while preserving Pi4/P61 fallback when
the driver never issues an explicit switch. A valid P96 surface is required
before RTG return.

RTG renderer batches 128 clean rows and increases each output conversion
slice from 256 to 512 pixels. Idle full-frame overhead dropped from
1,283 to 202 slices; a small changed frame from 1,337 to 257 slices in
host tests. These are STEP COUNTS, NOT measured Pi5 latency. The output
still scales 1366x768 to firmware 1920x1080 with one physical scanout
page; no tear-free or 1:1 RTG claim is made.

Local tests pass: original 68k SetSwitch packets, native blank
intro, RTG return, SysInfo fallback, four P96 pixel orders, moving,
removed and clipped cursor, indexed palette and native frame parity.
Actual WHDLoad launch and RTG redraw speed need physical Pi5 testing.

Unchanged: Emu68 JIT, AGA/Paula, chipset scheduler, P57 dual-RP1 USB
worker, Kickstart, Amiga RDB/SD layout, original VideoCore.card, Pi3/Pi4
boot entries and Workbench startup.

Build from emu68/ using bundled toolchains/aarch64-linux-gnu.cmake:
cmake -S . -B build-p65 -G Ninja -DCMAKE_TOOLCHAIN_FILE=toolchains/aarch64-linux-gnu.cmake -DCMAKE_BUILD_TYPE=Release -DTARGET=bcm2712 -DVARIANT=stormaga -DFRF_PI5_PI4_BOOT_PARITY=ON -DFRF_PI5_PI4_RTG_BACKEND=ON -DFRF_PI5_P40_DIAG=ON -DFRF_PI5_P43_USB_DIAG=ON -DFRF_PI5_P44_RTG=ON
cmake --build build-p65 -j4

Supporting chipset, bridge headers, exact P53 adapter static library,
linker scripts and P57 USB binary are bundled from the private P64 snapshot.
Original component licences remain applicable. P65 has NOT been installed
because the Pi5 SD card was not present in Studio during this build.


## Independent source rebuild (completed on 14 December 2026)

The private source snapshot was configured, fully compiled, linked and
converted to an AArch64 big-endian kernel image using the documented
CMake flags and bundled Pi5 chipset bridge and P53 adapter library.
Its 5,189,664-byte output differs from the archived P65 hardware
test image by exactly 64 bytes, in three small regions, due to
build-dependent header/debug/link metadata. Bit-identical output is
NOT claimed. The original P65 test artifact with SHA256
b05325340999814ca59d7f909ab18672f450583c87754aaf12d7eb285a2b8a1e
remains the only prepared candidate for physical Pi5 installation.

The successful independent build does not prove RTG display speed,
hardware-native WHDLoad handover, firmware framebuffer correctness
or boot stability. These await physical test results.
