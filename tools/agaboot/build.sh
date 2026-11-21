#!/bin/sh
# Amiga-side tools, m68k cross compiler, run from WSL.
#   wsl.exe -d Ubuntu-24.04 -- sh /mnt/c/LLM/Projects/AGA-PISTORM/tools/agaboot/build.sh
set -e
export PATH=/opt/amiga/bin:$PATH
cd "$(dirname "$0")"
m68k-amigaos-gcc -O2 -noixemul -o agaboot.new agaboot.c dopusmenu.c setup.c pointer.c picture.c rgbport.c
ls -l agaboot.new
