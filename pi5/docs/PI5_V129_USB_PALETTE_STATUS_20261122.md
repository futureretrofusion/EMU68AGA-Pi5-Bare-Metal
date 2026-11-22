# EMU68AGA Pi 5 v1.29 — Palette Evidence & RP1 USB Host Preparation

**22 November 2026 — PRIVATE DIAGNOSTIC CANDIDATE; PHYSICAL Pi5 v1.29 UNVERIFIED**

## Milestone: SysInfo 4.4 boots on real Pi5 v1.28

The user provided a photograph showing genuine SysInfo 4.4 running on the Raspberry Pi 5 through the native AArch64 big-endian Emu68 JIT and the transplanted AGA-Storm 1.122 core. No E-UAE CPU is used. This is a significant milestone but not a full implementation of the original Pi3/Pi4 feature set.

The display colours are inaccurate and the USB mouse is **not** operational, preventing the user from clicking the SysInfo speed gadget.

The Pi5 photo's palette HUD appears to report original COLOR17 `EE4444`, COLOR18 `000000`, COLOR19 approximately `EEECCC`. If correct, those are plausible red/black/cream mouse-pointer colours already programmed by the guest. Do not overwrite those original registers or globally swap RGB channels without evidence.

## v1.29 graphics diagnostics — no hardcoded colours

- `pi5_fb_rgb_v129.h`: one tested big-endian AGA ARGB-to-little-endian HDMI pixel formatter for RGB/BGR and 16/32 bits. Active in the BE video renderer; no new software palette.
- `be_payload_v129.c`: reports genuine COLOR0–6, COLOR17–19 and BPLCON3/BPLCON4 from original `aga_peek_color` and `aga_peek_reg`.
- Five RGB calibration squares are placed **outside the 800px AGA image** at the top-right of the 1280x720 screen: pure red, pure green, pure blue, neutral gray, and the guest's current COLOR17. These distinguish HDMI swizzle errors from incorrect original AGA palette or sprite selection.
- Original 68K custom register delivery, Copper palette writes, bitplane/sprite render modes, JIT, CIA and Paula are unchanged. This is a **diagnostic** for wrong palette, NOT a claim the graphics are corrected.

## Pi 5 USB — actual blocker and donor

RP1 provides TWO USB xHCI controllers via BCM2712 PCIe, unlike Pi4 VL805 or Pi3 DWC2. Current Pi5 code only has the original `pi5_aga119_hid_mouse` HID-to-Amiga register conversion; no physical RP1 xHCI host yet supplies true USB interrupt packets. HID counters legitimately remain zero.

New v1.29 source:
- `pi5_rp1_fdt_v129.c` — strictly bounded firmware DTB scan for RP1 and its two DWC3 USB nodes, linked into the LITTLE-endian boot stage. No unsafe PCIe/MMIO access.
- `pi5_rp1_xhci_v129.c` — guarded, read-only RP1 xHCI capability geometry decoder for PCIe windows `0x1F00200000`/`0x1F00300000`; injectable register reader, NOT yet physically activated.
- The same module parses real USB HID boot-mouse configuration descriptors to find a valid interrupt-IN endpoint.
- `pi5_usb_mouse_transport_v129.c` — versioned 32-byte BE/LE-neutral raw HID event mailbox format, publishes only actual supplied reports. Tests cover real signed deltas/buttons/wheel, version, sequence, CRC and torn-data rejection. **Not yet linked to RP1 USB hardware or the live guest loop.**

Important scheduler constraint: the successful Pi5 BE JIT runtime loops continuously on core0, so a same-core LE USB poller does not run until the JIT yields or returns. For full-speed input without disturbing the successful native 68K core, use an independent LE AArch64 core for RP1 PCIe/xHCI/USB host and a coherent cross-endian mailbox consumed by the BE JIT core; alternatively implement bounded BE->LE CPU slicing (requires a new JIT scheduler test). Neither physical route is implemented yet.

### Proven Pi5-specific USB donor (separate GPLv3 source tree)

Circle (GPL-3.0-or-later) was cloned on Studio-Main from:
`https://github.com/rsta2/circle` at revision `20bc3101116de089a9a6deb6d5d909725cbf26be`.

Its `CUSBSubSystem` boots the RP1 `CSouthbridge`, initializes both `CXHCIDevice` hosts, allocates coherent xHCI DMA ring memory, handles RP1 interrupts and supports real USB HID mouse and hotplug. `sample/10-usbmouse` builds successfully for `RASPPI=5,AARCH=64` with the installed `aarch64-linux-gnu-` cross compiler.

Standalone Circle reference image on Studio-Main:
`~/Downloads/FRF_PI5_CIRCLE_USB_DONOR/sample/10-usbmouse/kernel_2712.img` — **Circle standalone USB mouse demo**, 326128 bytes, built but hardware UNTESTED. It does NOT run Emu68 or SysInfo, and must NOT overwrite the working Pi5 EMU68AGA SD card without a separate deliberate test and backup.

Circle is GPLv3-or-later, while the EMU68 donor has MPL-2.0 components. Preserve all licenses and source attribution. The Circle source remains a **separate local upstream donor**, not copied or linked into the private Emu68 JIT tree. If Circle code is combined and distributed, check the GPL license obligations.

## Test results on Studio-Main

```
cd pi5/emu68gate
make -f Makefile.v129 -j4 all host-test
```

Verified:
- Native Pi5 BE+LE kernel image compiles, passes full Emu68 JIT / AGA / Kickstart / MMIO host and QEMU suite.
- RP1 xHCI geometry and boot HID descriptor parser: **27/27 pass**
- RP1 firmware Device Tree parser: **12/12 pass**
- BE AGA RGB -> LE HDMI byte formatter: **25/25 pass**
- LE↔BE physical-event wire mailbox: **28/28 pass on Linux and 28/28 on big-endian ARM64 QEMU**
- Native JIT donor TLSF stress 8192 genuine units, Kickstart ROM writable-bus no-op and FMOVEM v127 register preservation remain passing.
- Circle Pi5 standalone USB-mouse sample **build PASS**, physical USB enumeration **not yet verified**.

NOT verified: mouse USB enumeration on actual Pi5, RP1 PCIe/interrupt transfer rings under EMU68AGA, physical USB HID event delivery to Amiga JOY0DAT/POTGOR/CIAA, correct red mouse pointer on Pi5, actual SysInfo speed benchmark, full Workbench, or Pi5 v1.29 hardware boot.

## Next physical test

Preserve v1.28 as the last-known-working SysInfo build. If v1.29 is intentionally installed on the verified Pi5 FAT boot partition, boot and photograph COLOR0–6, COLOR17–19, BPLCON3/4 and the five top-right calibration swatches next to SysInfo. v1.29 deliberately will **not** yet respond to a physical USB mouse. The Circle standalone demo can be tested on a separate spare card to verify RP1 USB hardware and the mouse, without risking the Amiga SD.

The priority for v1.30 is actual RP1 PCIe handoff, native xHCI HID report polling, coherent dual-core delivery into `pi5_aga119_hid_mouse`, then the user's SysInfo speed test.

Private source repository: https://github.com/futureretrofusion/EMU68AGA-Pi5-Bare-Metal
