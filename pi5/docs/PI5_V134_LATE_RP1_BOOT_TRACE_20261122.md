# EMU68AGA Pi5 v1.34 — black-screen mitigation: LATE RP1 host + ACT LED boot diagnostics
Date: 22 Nov 2026.

The original v1.28-v1.29 bare-metal native BE EMU68 JIT booted
actual SysInfo on Pi5. The combined v1.31 (Circle ARM0 native RP1
USB/fan + original native EMU68AGA on ARM1) was observed as a
BLACK SCREEN on physical Pi5. The v1.31 kernel was byte-verified
on the Pi5 FAT32 and [pi5] selects it correctly. We must not
claim the issue is a bug in original native BE JIT or AGA.

Review found that Circle's upstream lib/sysinit.cpp initializes
CSouthbridge/PCIe early before CKernel::Initialize. On link failure
its built-in error_halt(3) blinks Pi5 green ACT LED three times
repeatedly, before any HDMI text is possible. The v1.31 application
also preferred serial logs so after startup any failed RP1 xHCI
initialization may be invisible. Precise hardware failure stage is
NOT YET PROVEN.

v1.34 changes:
- Build Circle with -DNO_SOUTHBRIDGE_EARLY. Static check proves
  lib/sysinit.o no longer references CSouthbridge::Initialize().
- CKernel.Initialize uses ACT LED diagnostic stages 1-8, and writes
  an HDMI/serial status as soon as CScreenDevice initializes.
- Native RP1 PCIe/USB host initializes after the IRQ+timer and
  framebuffer/loggers are ready. This lets failures be diagnosed
  rather than the firmware returning blank display.
- GPIO45 Active Cooler CCPUThrottle instance is allocated ONLY
  once native PCIe/xHCI returns success; RP1 GPIO is not accessed
  from an early constructor. A missing gpiofanpin=45 prevents
  launching the JIT benchmark.
- Original BE/LE EMU68AGA v1.31 JIT payload embedded BYTE IDENTICAL.
  The RGB red/blue correction, AGA core, Kickstart initrd, FMOVEM
  and 68K mouse JOY0DAT/CIAA/POTGOR bridge are unmodified.
- Hardware RP1 USB, fan and core1 PSCI CPU_ON are unverified;
  a black screen might still persist due firmware/HMDI mismatch
  or a separate bug. This is an EXPERIMENTAL diagnostic.

Circle early sysinit error patterns BEFORE the app:
- 2 repeating flashes: interrupt subsystem init failure
- 3 repeating flashes: RP1 PCIe southbridge init failure
With v1.34 NO_SOUTHBRIDGE_EARLY the latter should not occur before app.

App stages emitted as short green ACT LED groups:
- 1: Circle application entered
- 2: framebuffer initialization attempted
- 3: logger/optional serial active
- 4: timer + IRQ initialized
- 5: starting RP1 PCIe/xHCI bringup
- 6: RP1 xHCI succeeded and Active Cooler GPIO45 initialized
- 7: about to launch native EMU68 on ARM core1
- 8: PSCI accepted core1 launch
- 9 repeating flashes: application initialization failed.

Install on verified 116.5GB Pi5 /dev/sdg1 UUID FEE6-7C20
only after preserving current config and kernel. Copy image
as an additional file; modify ONLY [pi5] kernel= filename.
Keep kernel_address=0x04000000 and
cmdline=cmdline-pi5-v131.txt
containing gpiofanpin=45 socmaxtemp=55 fast=true.
Do not alter original global cmdline, ROM/ADF initramfs,
Pi3/Pi4 settings, Amiga RDB or 7.5GB Cruzer Glide card.

Rollback: restore [pi5] kernel=
frf-pi5-emu68-sysinfo-v129-palette-rp1-discovery.img,
kernel_address=0x80000,
remove [pi5] cmdline override.
Previous original v1.29 config/cmdline and full 1GB
FAT32 pre-v1.31 image exist in Studio-Main Downloads.

Circle is GPLv3+. The combined Circle+EMU JIT binary
includes other GPL2-only/MPL components. Keep it as local
owner-only experimental testing, not a distributable
GitHub binary before license audit.


## Actual card installation, completed on Studio-Main

Card re-enumerated from previous /dev/sdg to /dev/sde via
Generic Mass-Storage USB reader after the v1.31 black screen.
Reconfirmed the 116.5GB actual Pi5 card by the original MBR
SHA fingerprint 29e822f8..., FAT UUID FEE6-7C20 and
existing exact v1.31 kernel SHA256.

The card had a FAT32 dirty flag after the failed boot.
Saved a **complete, byte-verified 1,073,741,824-byte raw snapshot** of
the current v1.31 FAT32 boot partition on Studio-Main before repair:
~/Downloads/EMU68AGA_PI5_V134_LATE_RP1_USB_BOOT_DIAG_20261122/
BACKUP_V131_BEFORE_V134/FAT32_V131_DIRTY_PRE_REPAIR.img
SHA-256 e5cea00b065f30d645cd262aa474384dd4b6befd4f0eae332fb8fa13d05cc116

fsck.vfat -av corrected dirty flag and reclaimed unconnected
clusters; following fsck.vfat -nv returned 0.

v1.34 image written as new FAT32 file and SHA verified:
frf-pi5-emu68-usb-fan-rgb-v134-bootdiag.img
SHA256 0164b3c75f256baed7c630bb14be10fabf1fd913fb6195aa9969bad5c3c430ae

Updated ONLY [pi5] kernel selection, preserving:
kernel_address=0x04000000
cmdline=cmdline-pi5-v131.txt
initramfs PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin 0x01000000

Retained the original v1.31 and known-booting v1.29 kernel,
original Pi3/Pi4, global cmdline, original Kickstart/SysInfo
media and Amiga RDB. Copied exact v1.31 kernel, config and
cmdline into off-card BACKUP_V131_BEFORE_V134, and also
saved config-v131-before-v134.txt on FAT32.

Verified selected [pi5], image SHA, original files, synced,
unmounted /dev/sde1, final fsck.vfat -nv returned 0,
powered off /dev/sde USB reader. v1.34 is READY FOR
PHYSICAL HARDWARE TEST, NOT CONFIRMED TO BOOT OR USB WORK.

### User's next action

Remove SD card, boot on Pi5 with wired USB mouse direct to a USB
port and official Active Cooler on 4-pin header. **Film green
ACT LED patterns** if HDMI remains black. Circle's unchanged
pre-main error_halt uses 2 flashes for IRQ init failure; with
v1.34 RP1 is deferred until after logger and displays, so
failure should be visible or should end with 9 repeated
ACT LED flashes from main(). Internal stage markers 1-8 show
app -> framebuffer -> logger -> IRQ -> RP1 bringup -> fan ->
EMU core1 launch -> PSCI accepted. Record last visible
stage or blink count, plus whether fan spins. Do not guess.
