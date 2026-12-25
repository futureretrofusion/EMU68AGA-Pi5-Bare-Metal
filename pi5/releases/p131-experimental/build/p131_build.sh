#!/bin/bash
# P131 = P130 + boot data boxes on the right. New folders only. No SD writes, no publishing.
set -e
H=/home/user; PI5=$H/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5; W=$H/.local/state/guardian-pc-bridge/workspace/p127
O=$PI5/p130_aga_picture; T=$PI5/p131_boot_post; K=$T/emu68; U=$H/Downloads/EMU68AGA_PI5_P131_BOOT_POST_20261225; P0=$H/Downloads/EMU68AGA_PI5_P130_AGA_PICTURE_20261225
mkdir -p $T $U/source $U/BOOT; [ -d $K ] || rsync -a --exclude='build*' $O/emu68/ $K/
for l in chipset119 chipset122 stormaga_upstream_adapter; do [ -e $T/$l ] || ln -s ../$l $T/$l; done
cp $O/P127_LE_USB.bin $T/; tar xzf $W/p131_src.tgz -C $U/source; cp $W/p131_build.sh $U/source/
python3 -I $U/source/p131_patch.py $K $O/emu68 $U/source
grep -q "$T/P127_LE_USB.bin" $K/src/stormaga/stormaga_usb_worker_p31.c
cd $U; diff -ruN -x 'build*' $O/emu68/src $K/src > P130_TO_P131.diff || true
rm -f $K/build-p131/CMakeCache.txt
cmake -G Ninja -S $K -B $K/build-p131 -DCMAKE_TOOLCHAIN_FILE=$K/toolchains/aarch64-linux-gnu.cmake -DCMAKE_BUILD_TYPE=Release -DVARIANT=stormaga -DTARGET=bcm2712 -DFRF_PI5_PI4_BOOT_PARITY=ON -DFRF_PI5_P40_DIAG=OFF -DFRF_PI5_P43_USB_DIAG=OFF -DFRF_PI5_P44_RTG=OFF -DFRF_PI5_PI4_RTG_BACKEND=OFF > CONFIGURE.log 2>&1 || { tail -8 CONFIGURE.log; exit 1; }
ninja -C $K/build-p131 > BUILD.log 2>&1 || { grep -E 'error|FAILED|undefined' BUILD.log | cut -c1-240 | head; echo BUILD_FAILED; exit 1; }
IMG=BOOT/emu68-pi5-p131-boot-post-TEST.img; cp $K/build-p131/Emu68.img $IMG; cp -r $P0/AMIGA $U/
sed -e 's/^EMU68AGA Pi 5 - P130.*/EMU68AGA Pi 5 - P131 BOOT DATA BOXES ON THE RIGHT, on top of P130 (25 December 2026)/' -e 's/^Rollback: P129. In/Rollback: P130, or P129: for P129 in/' $P0/README.txt > README.txt
sha256sum $IMG | tee SHA256.txt
python3 -I -c "import sys;a=open(sys.argv[1],'rb').read();b=open(sys.argv[2],'rb').read();print('SIZE',len(a),'WORKER',a.count(b),'P131',a.count(b'EMU68AGA PI5  P131'),'OLD',a.count(b'PI5 BOOT POST /'))" $IMG $T/P127_LE_USB.bin
echo P131_BUILD_OK
