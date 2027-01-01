# Known issues of 1.129-Pi5 P141

- **PowerPC with Kickstart 3.1** no longer crashes in the emulator test of our Pi 3 version. It is not confirmed on a real Pi yet. If it
  crashes, take `ppc=on` out of `cmdline.txt`. Kickstart 3.2 has not been tested.
- **PowerPC on the Pi 5**: AmigaOS starts with it on, but WarpOS programs still need reports. HDMI sound shares a core with
  the picture while it is on.
- **The menu's settings are not saved** on the Pi 5 yet.
- **The menu over the Workbench** came with P140 and has no confirmed hardware report yet.
- **F12** alone does not open the menu; use Ctrl + F9.
- **VideoCore 2.0** (`VideoCore.card` 2.x) has not been run on a real Pi 5. Use `VideoCore5.card` 1.2.
- **3D**: the kernel switches the Pi 5's 3D unit on and lists it for `ogles3.library`. That library has not been tried with
  this kernel. We know of no MiniGL for the Pi 5.
- **agaboot**: its question for the chipset's version is not answered.
- **Neptune / Poseidon** cannot use the Pi 5's USB ports: the kernel owns them.
- WHDLoad compatibility varies by game and demo.
