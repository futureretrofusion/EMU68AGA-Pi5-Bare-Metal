#!/bin/bash
# go: in the background; else: show the result
H=/home/user; PI5=$H/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5; W=$H/.local/state/guardian-pc-bridge/workspace/p127
T=$PI5/p141_ppc31; K=$T/emu68; A=$T/adapter; U=$H/Downloads/EMU68AGA_PI5_P141_PPC31_20261231; L=$W/p141.log
if [ "$1" = go ]; then rm -f $L; ( setsid nohup bash $0 build > $L 2>&1 & ); exit; fi
if [ "$1" != build ]; then for i in $(seq 50); do grep -qE '^(P141_BUILD_OK|FAILED)' $L 2>/dev/null && break; sleep 1; done; tail -20 $L | cut -c1-220; exit; fi
set -e; trap 'echo FAILED line $LINENO' ERR
mkdir -p $U/source
for l in chipset119 chipset122 stormaga_upstream_adapter; do [ -e $T/$l ] || ln -s ../$l $T/$l; done
C=$PI5/chipset122/core
B=$H/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu
F="-O2 -std=gnu11 -mbig-endian -march=armv8-a+crc -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mstrict-align -I$C/include -I$C/src -I$PI5/stormaga_upstream_adapter"
$B-gcc $F -c $A/playfield.c -o $A/09_playfield.o; $B-gcc $F -mno-outline-atomics -DAGA_PISTORM -c $A/custom.c -o $A/07_custom.o
$B-ar r $A/libstormaga_emu68_pi5.a $A/09_playfield.o $A/07_custom.o
cmake -G Ninja -S $K -B $K/build-p141 -DCMAKE_TOOLCHAIN_FILE=$K/toolchains/aarch64-linux-gnu.cmake -DCMAKE_BUILD_TYPE=Release -DVARIANT=stormaga -DTARGET=bcm2712 -DFRF_PI5_PI4_BOOT_PARITY=ON -DFRF_PI5_P40_DIAG=OFF -DFRF_PI5_P43_USB_DIAG=OFF -DFRF_PI5_P44_RTG=OFF -DFRF_PI5_PI4_RTG_BACKEND=OFF > $U/CONFIGURE.log 2>&1
ninja -C $K/build-p141 > $U/BUILD.log 2>&1 || { grep -E 'error|undefined' $U/BUILD.log | cut -c1-200 | head; false; }
IMG=$U/BOOT/emu68-pi5-p141-ppc31-TEST.img; cp $K/build-p141/Emu68.img $IMG.raw; cp $K/build-p141/overlays/vc5-hdmi.dtbo $U/BOOT/overlays/
python3 -I $W/swapsplash.py $IMG.raw $W/old5.bin $W/splash1226.rgb565 $IMG || true
[ -s $IMG ] || cp $IMG.raw $IMG; mv $IMG.raw $U/
cp $A/playfield.c $A/custom.c $W/p141src.tgz $W/p141_make.sh $U/source/
python3 -I - $IMG $T/P127_LE_USB.bin $W/splash1226.rgb565 <<'P'
import sys
a,b,c=[open(x,'rb').read() for x in sys.argv[1:4]]
print('SIZE',len(a),'USB_WORKER',a.count(b),'SPLASH',a.count(c),'P141',a.count(b'EMU68AGA PI5  P141'),'old',a.count(b'EMU68AGA PI5  P1'+b'39'))
P
sha256sum $IMG | tee $U/SHA256.txt
echo P141_BUILD_OK
