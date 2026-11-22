# Circle Raspberry Pi 5 USB Mouse — Independent Hardware Reference

**NOT EMU68AGA. NOT SYSINFO. NEVER FLASH OVER A WORKING AMIGA BOOT CARD.**

This is a separate, fully source-provided GPLv3+ native AArch64 bare-metal mouse demo, built from the upstream Circle project:

- Upstream: https://github.com/rsta2/circle
- Exact Git commit: `20bc3101116de089a9a6deb6d5d909725cbf26be`
- Sample: `sample/10-usbmouse`
- Pi: Raspberry Pi 5 `RASPPI=5 AARCH=64`
- Built with: `./configure -r 5 -p aarch64-linux-gnu- --kernel-max-size 16`, `./makeall`, `make -C sample/10-usbmouse -j4`.
- Built image: `kernel_2712.img`, approximately 319 KiB.
- Source archive: `CIRCLE_SOURCE_20bc310.tar.gz` — upstream GPL code at exact revision.
- License: `CIRCLE_GPLv3_LICENSE.txt`, original authorship preserved.

### What it proves if it runs

On a **spare Pi 5 boot card** with standard compatible firmware, configure the [pi5] boot entry to use `kernel_2712.img`. Boot the Circle image with a USB mouse connected to a Pi 5 USB port. A live pointer and drawing with the mouse buttons establish that Circle's native RP1 PCIe, xHCI and HID stack works on this hardware. Mouse hotplug is supported by this sample.

This demo does NOT boot Kickstart, does NOT launch AmigaDOS or SysInfo, and is NOT the USB host integrated into EMU68AGA. It should only be used as an optional reference diagnostic if a spare Pi 5 boot card is available. No modifications have been made to the user's tested v1.28 EMU68AGA card.

To integrate it with SysInfo, preserve the original native EMU68 big-endian JIT and AGA-Storm, port or separately link the RP1 PCIe/host/IRQ facilities, and deliver physical mouse button/delta/wheel events through an LE↔BE shared mailbox to `pi5_aga119_hid_mouse()`. The current Pi 5 EMU68 runtime occupies the main ARM core continuously, so either a second LE core or a bounded BE↔LE scheduler is needed for continuous host USB event handling.

**Status:** build PASS; physical Raspberry Pi 5 USB demo UNTESTED. 
