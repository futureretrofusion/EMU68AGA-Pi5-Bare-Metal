# Pi5 EMU68AGA v1.31 — Native USB + Active Cooler + RGB fix

Status: Experimental physical hardware-test candidate, installed on the owner's real Pi5 SD card on 22 November 2026. The image has NOT yet booted on Pi5 hardware.

## Why

The working v1.29 SysInfo Pi5 photograph showed RED/GREEN/BLUE calibration squares displayed BLUE/GREEN/RED, so the red and blue framebuffer channels were swapped. Green was not missing. v1.31 corrects the final AGA RGB-to-firmware framebuffer byte packing, preserving all original Amiga COLORxx values and sprite banking.

v1.29 had no native physical USB input host and no cooling fan controller. v1.31 uses the Circle RP1 native xHCI host on A76 little-endian core0 and the original AGA/Emu68 big-endian native ARM64 JIT on A76 core1.

Circle's native HID mouse reports are placed in a 4KB physical ARM-only ring at 0x02600000 and consumed by original pi5_aga119_hid_mouse() to update JOY0DAT, CIAA and POTGOR. GPIO45 on the official Pi5 Active Cooler is controlled by Circle CCPUThrottle, fan ON above 55C, OFF below 50C. Temperature is checked periodically by the Circle host core. No Poseidon or extra 68000 emulator.

The original 11,538,432 byte native LE/BE Emu68 image, Kickstart ROM and SysInfo disk loader are retained. The Circle high-loaded image at 0x04000000 embeds the identical Emu68 image and boots a second ARM core at 0x00080000. It does not include licensed Kickstart or ADF media: they are passed by the original firmware initramfs at 0x01000000.

## Studio-Main tests

- v1.31 make all host-test: PASS
- RGB hardware-photo based test: 31/31 PASS
- LE/BE shared mouse FIFO: 12690 tests per architecture PASS (v130)
- Original Amiga JOY0DAT/CIAA/POTGOR input bridge: 20/20 both host and ARM BE/QEMU PASS
- Full JIT/TLSF 8192 unit stress, ROM probe, FMOVEM FPU and return frame regressions PASS
- Circle native RP1 USB + GPIO45 fan kernel: compiled and ELF/embedded payload verified
- Circle hybrid image: 11,872,776 bytes, SHA-256 5bf23a0be12dcbfa95f34863c503ae4418e36ebf64e3efcad4f1ba2f60115e5d
- Native embedded payload: SHA-256 99ef06ba3b2aa6b8e578095f3e1392a4f77bbd40c48c939f68d773cd5a1d5823

NOT VERIFIED on physical hardware: RP1 USB, fan GPIO45 output, core1 handoff, original SysInfo boot and benchmark, repaired HDMI colors and hotplug.

## Actual Pi5 SD installation

Correct inserted card was /dev/sdg 116.5GB Generic STORAGE DEVICE 000000000819, FAT32 /dev/sdg1 UUID FEE6-7C20, Amiga RDB /dev/sdg2. Another 7.5GB USB stick has the same EMU68 label and FAT UUID, and WAS NOT modified.

Verified a full 1GB raw backup of /dev/sdg1 before writing; old v1.29 kernel, config and cmdline also backed up to:

~/Downloads/EMU68AGA_PI5_V131_USB_MOUSE_FAN_RGB_20261122/BACKUP_V129_BEFORE_V131/

Installed new FAT32 file frf-pi5-emu68-usb-fan-rgb-v131.img and modified only [pi5]:
  kernel=frf-pi5-emu68-usb-fan-rgb-v131.img
  kernel_address=0x04000000
  cmdline=cmdline-pi5-v131.txt
  initramfs PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin 0x01000000

New Pi5-only command line:
  frf_virtual_aga=1 gpiofanpin=45 socmaxtemp=55 fast=true

Original global cmdline.txt, Pi3/Pi4 settings, Amiga RDB, Kickstart initramfs and v1.29 image left untouched. Config bytes and kernel SHA confirmed. Final FAT32 fsck returned 0; /dev/sdg was unmounted and safely powered off.

## Hardware test / expected diagnostics

Boot Pi5 with official Active Cooler on the dedicated 4-pin fan connector and wired USB mouse directly in a Pi USB port, not via hub. Observe fan activity. If Circle initializes, it should report RP1/xHCI ready and launch native Emu68 on core1. If original SysInfo opens, HDMI calibration should show red/green/blue/grey/red pointer colour instead of blue/green/red. The real HID HUD HST should be 1 (host) or 3 (enumerated mouse), and USB event counter should increment as physical mouse moves. Click SysInfo and run its actual MIPS benchmark.

If blank/failed, record screen, fan activity and USB status before rolling back.

## Rollback

From Studio-Main Pi5 boot FAT32, change ONLY [pi5] back to:
  kernel=frf-pi5-emu68-sysinfo-v129-palette-rp1-discovery.img
  kernel_address=0x80000

Remove [pi5] cmdline=cmdline-pi5-v131.txt. Existing global cmdline.txt was never edited. Original full v1.29 config is on SD as config-v129-before-v131.txt and on Studio-Main.

## Source and licensing

Versioned native sources at pi5/emu68gate/Makefile.v131 and pi5_fb_rgb_v131.h, test_pi5_fb_rgb_v131.c, be_payload_v131.c, le_main_v131.c, display_emu68_v131.c, embed_v131.S.

Circle GPLv3+ fork at ~/Downloads/FRF_PI5_CIRCLE_EMU68_DUALCORE_v130/ ; new hybrid sample sample/46-frf-emu68-pi5-usb-rgb-v131. Combined local image is private owner-only test and must not be published/distributed until GPLv3/GPL2-only/MPL-2.0 licensing compatibility is addressed. Do not upload original Kickstart/ADF or the combined binary into source repository.

Source project: https://github.com/futureretrofusion/EMU68AGA-Pi5-Bare-Metal
