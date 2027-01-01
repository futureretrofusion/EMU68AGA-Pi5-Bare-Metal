# Installing 1.129-Pi5 P141

Keep a copy of your present `config.txt` and kernel. You need a Kickstart ROM of your own and AmigaOS on an Amiga partition.

## New card
1. Copy everything in `BOOT` of the zip to the FAT32 boot partition.
2. Put your ROM at `ROMS/kickstart.rom`. We recommend the CaffeineOS 2 MB ROM.
3. For RTG install `VideoCore5.card` 1.2 in AmigaOS. It is not included.

## Card with an older version
1. Copy `emu68-pi5-p141.img` to the boot partition and `overlays/vc5-hdmi.dtbo` to its `overlays` folder.
2. In the `[pi5]` part of `config.txt` change `kernel=` and add, if missing:

```
dtoverlay=vc5-hdmi,width=1280,height=720,refresh=50
framebuffer_depth=32
framebuffer_ignore_alpha=1
```

`width`, `height` and `refresh` are the HDMI mode. The Pi 5's firmware does not follow `hdmi_group` and `hdmi_mode`.

## PowerPC
Off by default. Add `ppc=on` to the one line of `cmdline.txt` to switch it on, or use the menu. With Kickstart 3.1 it no
longer crashes in the emulator test of our Pi 3 version, but that is not confirmed on a real Pi yet.

## One card for several Pis
On the Pi 5 with `VideoCore5.card` the modes can be listed as "uaegfx", and the same mode number can mean another size than on
the Pi 3 and Pi 4: a Workbench saved as 1280x720 there may open as 1920x1080 here. The driver on the Pi 5 has its own list
(`DEVS:Picasso96Settings`), the one on the Pi 3 and 4 uses `DEVS:Picasso96Settings.PI`. With Picasso96Mode give the size you use the
same mode number in both lists, and keep a copy of the files first.

CaffeineOS loads its Workbench mode from `ENVARC:Sys/screenmode.prefs.PI`. Use its own **SetScreenmode** to change it; what the
normal ScreenMode prefs saves is not used at the next start.
