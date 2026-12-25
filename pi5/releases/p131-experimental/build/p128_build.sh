#!/bin/bash
# P128 = P127 + H6 R74/R76 fixes. New folders only. No SD writes, no publishing.
set -e
H=/home/user; PI5=$H/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5; W=$H/.local/state/guardian-pc-bridge/workspace/p127
O=$PI5/p127_usb_plug_and_play; T=$PI5/p128_usb_h6_fixes; K=$T/emu68; U=$H/Downloads/EMU68AGA_PI5_P128_USB_H6_FIXES_20261225
P7=$H/Downloads/EMU68AGA_PI5_P127_USB_PLUG_AND_PLAY_20261225
OL=$PI5/emu68_p69_cpu3_unified_present_from_p68/p68_adapter/libstormaga_emu68_pi5.a
HC=$H/Downloads/A1200-Pi3-port/RE_T03/H6_BAREMETAL_TX6P/emu68_h6_port_r46_sysinfo/src/stormaga/playfield.c
mkdir -p $T/adapter $U/source $U/BOOT; [ -d $K ] || rsync -a --exclude='build*' $O/emu68/ $K/
for l in chipset119 chipset122 stormaga_upstream_adapter; do [ -e $T/$l ] || ln -s ../$l $T/$l; done
cp $O/P127_LE_USB.bin $T/; cp $W/p128_patch.py $W/p128_build.sh $W/../r76_patch.py $U/source/
C=$PI5/chipset122/core
python3 -I $W/p128_patch.py $K $O/emu68 $W/../r76_patch.py $C/src/playfield.c $T/adapter/playfield.c
B=$H/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu
F="-O2 -std=gnu11 -mbig-endian -march=armv8-a+crc -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mstrict-align -I$C/include -I$C/src -I$PI5/stormaga_upstream_adapter"
A=$T/adapter; mkdir -p $A/ref; $B-gcc $F -c $C/src/playfield.c -o $A/ref/09_playfield.o; $B-ar p $OL 09_playfield.o > $A/ref/lib.o
for x in ref/09_playfield ref/lib; do $B-objcopy -O binary -j .text $A/$x.o $A/$x.text; done
cmp $A/ref/09_playfield.text $A/ref/lib.text && echo ORIGINAL_OBJECT_REPRODUCED || { echo OBJECT_DIFFERS; exit 1; }
# compiled from here and from the H6 R76 tree, the core must be the same code
strip(){ gcc -fpreprocessed -dD -E -P "$1" | tr -s ' \t' ' ' | sed 's/^ //'; }
strip $A/playfield.c > $A/ref/a; strip $HC > $A/ref/b
cmp $A/ref/a $A/ref/b && echo SAME_CODE_AS_H6_R76 || { diff $A/ref/a $A/ref/b | head; echo DIFFERS_FROM_H6; exit 1; }
$B-gcc $F -c $A/playfield.c -o $A/09_playfield.o; cp $OL $A/; $B-ar r $A/libstormaga_emu68_pi5.a $A/09_playfield.o
grep -q "$T/P127_LE_USB.bin" $K/src/stormaga/stormaga_usb_worker_p31.c || { echo INCBIN_PATH_BAD; exit 1; }
cd $U; { diff -ru -x 'build*' $O/emu68/src $K/src; diff -u $C/src/playfield.c $A/playfield.c; } > P127_TO_P128.diff || true
rm -f $K/build-p128/CMakeCache.txt
cmake -G Ninja -S $K -B $K/build-p128 -DCMAKE_TOOLCHAIN_FILE=$K/toolchains/aarch64-linux-gnu.cmake -DCMAKE_BUILD_TYPE=Release -DVARIANT=stormaga -DTARGET=bcm2712 -DFRF_PI5_PI4_BOOT_PARITY=ON -DFRF_PI5_P40_DIAG=OFF -DFRF_PI5_P43_USB_DIAG=OFF -DFRF_PI5_P44_RTG=OFF -DFRF_PI5_PI4_RTG_BACKEND=OFF > CONFIGURE.log 2>&1 || { tail -8 CONFIGURE.log; exit 1; }
ninja -C $K/build-p128 > BUILD.log 2>&1 || { grep -E 'error|FAILED|undefined' BUILD.log | cut -c1-220 | head -20; echo BUILD_FAILED; exit 1; }
IMG=BOOT/emu68-pi5-p128-usb-h6-fixes-TEST.img; cp $K/build-p128/Emu68.img $IMG; cp -r $P7/AMIGA $U/
sed -e 's/P127 USB PLUG AND PLAY/P128 USB PLUG AND PLAY + H6 FIXES/' -e 's/emu68-pi5-p127-usb-plug-and-play-TEST/emu68-pi5-p128-usb-h6-fixes-TEST/' -e 's/^Rollback: P126/Rollback: P127, P126/' -e '/^NOT IN THIS BUILD/d' $P7/README.txt > README.txt
cat >> README.txt <<'EOF'
FROM H6  R74: 68k code in chip RAM is always read fresh (no stale code).
         R76: per-plane modulo and mid-line DDFSTOP (Lionheart), and the
         CIA interrupt level fix (Jesus on E's, already in P127).
         Vertical window change on its own line (AGA-STORM 1.125, Lollypop).
         R75 changes an H6-only setting and is not needed here.
EOF
sha256sum $IMG | tee SHA256.txt
python3 -I -c "import sys;a=open(sys.argv[1],'rb').read();b=open(sys.argv[2],'rb').read();print('SIZE',len(a),'WORKER',a.count(b),'P128',a.count(b'P128 USB AND H6'),'P127',a.count(b'P127 USB PLUG'))" $IMG $T/P127_LE_USB.bin
aarch64-linux-gnu-nm $K/build-p128/Emu68.elf | grep -c stormaga_code_ptr; grep warning BUILD.log | grep -E 'cache\.c|protocol' | cut -c1-180 | sort -u | head -5
echo P128_BUILD_OK
