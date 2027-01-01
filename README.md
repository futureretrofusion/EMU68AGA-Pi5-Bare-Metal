<p align="center">
  <img src="assets/EMU68AGA_Pi5_README_Banner.webp" alt="EMU68AGA Baremetal Pi5 splash banner" width="100%">
</p>

# EMU68AGA Bare Metal — Raspberry Pi 5

**Future Retro Fusion | Standalone bare-metal Amiga/AGA system for the Raspberry Pi 5**

It integrates Emu68 and the AGA-Storm (formerly AGA-PiStorm) virtual chipset with our own USB and menu for the Pi 5.
No Amiga and no PiStorm adapter are needed, and there is no Linux under it.

## Latest version: 1.129-Pi5 P141 (experimental)

> **This is an experimental test version.** Expect faults, keep a backup of your SD card and keep your old kernel to go back to.
> We need people to test it: please
> [report what works and what does not](https://github.com/futureretrofusion/EMU68AGA-Pi5-Bare-Metal/issues).

**[Download](https://github.com/futureretrofusion/EMU68AGA-Pi5-Bare-Metal/releases/tag/v1.129-Pi5-P141)** | **[Source](pi5/releases/p141-experimental)** | **[Installing](docs/INSTALL_P141.md)** | **[Known issues](KNOWN_ISSUES.md)**

| Part | Version |
|---|---|
| EMU68AGA Bare Metal (our software) | 1.129-Pi5 P141 |
| Emu68, the processor | **26.0**, by Michal Schulz and contributors |
| AGA-Storm, the chipset | processor parts of **1.129**, chipset core of 1.122, by Astair86 |
| PowerPC | from Emu68 26.0, `powerpc.library` 17.15. Off unless you switch it on |

**Fixed since P140**

- **PowerPC with Kickstart 3.1** no longer crashes at start-up (alert 8000 0006). The PowerPC library called an exec function,
  `NewMinList()`, that Kickstart 3.1 does not have.
- **`ppc=off` in `cmdline.txt` switches the PowerPC off.** In P140 it switched it **on**, so our advice to use it with
  Kickstart 3.1 was wrong.

**What is new since P131**

- **HDMI at 1280x720, 50 Hz**, or another mode you set in `config.txt`. The kernel sets it itself, on either HDMI port.
- **The menu**: Ctrl + F9. Picture settings, Kickstart and start-up drive, disks, machine settings and safe switching off.
  It is now drawn over the Workbench instead of on a screen of its own.
- **PowerPC** for WarpOS programs, on a processor core of its own.
- **A memory alert is gone**: `powerpc.library` freed an address of 0, which AmigaOS reported as alert 0100 000F.
- **Emu68 26.0** and the newer AGA-Storm processor code.

### Which ROM? We recommend the CaffeineOS 2 MB ROM

| Kickstart | PowerPC off (`ppc=off`) | PowerPC on (`ppc=on`) |
|---|---|---|
| CaffeineOS 2 MB ROM | Works, this is what we test with | Starts; this is the only ROM we test PowerPC with |
| Kickstart 3.1 | Not tested by us on the Pi 5 | No longer crashes in the emulator test of our Pi 3 version; not confirmed on a real Pi yet |
| 3.2 and others | Not tested by us | Not tested by us |

You only need PowerPC for WarpOS programs. If an older Kickstart or Workbench crashes, take `ppc=on` out of `cmdline.txt`
first. No ROM is included: you supply your own.

### agaboot

`agaboot` is AGA-Storm's own tool and comes with [AGA-Storm](https://astair86.itch.io/aga-storm); it is not included here. On the
Pi 5 it can set the picture: size, scaling, scanlines, shape, mask, softness, brightness, position and crop. Its question for the
chipset's version is not answered yet, so a check for it can fail.

### VideoCore 2.0

- **Use `VideoCore5.card` 1.2 for RTG for now.** That is the driver we test with on the Pi 5.
- VideoCore 2.0 has one `VideoCore.card` for the Pi 3, 4 and 5. This kernel is prepared for it (its frame interrupt is
  handled), **but it has not been run on a real Pi 5**. Reports are welcome; keep the old driver to go back to.
- The Workbench opens in the wrong size when one card is used in several Pis? See [Installing](docs/INSTALL_P141.md#one-card-for-several-pis).

### Saving the menu's settings

**The Pi 5 version cannot save the menu's settings yet.** They last until you switch off. What must stay is set in
`config.txt` and `cmdline.txt`. On the Pi 3 (from RC52) and the Pi 4 (from RC53) saving works, and there the kernel can be **in any
folder** of the card; it no longer has to be in the root folder.

### Keys

| Key | What it does |
|---|---|
| Ctrl + F9, or Ctrl + Left Alt + F12 | The menu. At power-on: Kickstart and start-up drive |
| Ctrl + Left Shift + F1 to F4 | Disk 1 to 4 into DF0 |
| Ctrl + Amiga + Amiga | Resets the Amiga |
| Ctrl + Left Shift + F11 | Restarts the Pi |
| Left Alt + Left Shift + F12 | Diagnostics |

F12 alone does not open the menu on the Pi 5 yet.

## Other versions

- [Raspberry Pi 3](https://github.com/futureretrofusion/EMU68AGA-Bare-Metal)
- [Raspberry Pi 4](https://github.com/futureretrofusion/EMU68AGA-Pi4-Bare-Metal)

The notes of the first development versions (November 2026) are in [docs/HISTORY_NOVEMBER_2026.md](docs/HISTORY_NOVEMBER_2026.md).

## Contributors and testers

- **Balfourd**: USB testing on the Pi 3 and Pi 4
- **D Vogel**: AGS bare metal testing
- **Gennaro gtv3000**: kernel and USB joypad testing
- **RetroPsyche**: PiStorm and TheA1200 testing

Thank you all for your help with EMU68AGA.

## Credits and licences

This build depends on the original work of **Emu68** by Michal Schulz and contributors, its **Raspberry Pi 5 support** by Claude
Schwarz (captain-amygdala), and **AGA-Storm** by Astair86. Please support them:
[Emu68](https://github.com/michalsc/Emu68), [AGA-Storm](https://astair86.itch.io/aga-storm).

The AGA-Storm chipset code is GPL-2.0-only and Emu68 is MPL-2.0. Notices are kept in each file.
No Kickstart ROM, AmigaOS software, games, disk images, PiStorm firmware or VideoCore drivers are distributed here.
