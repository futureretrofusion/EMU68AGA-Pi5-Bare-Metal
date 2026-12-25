#!/bin/bash
# P130 = P129 + AGA picture on CPU3 at full screen resolution. New folders only. No SD writes, no publishing.
set -e
H=/home/user; PI5=$H/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5; W=$H/.local/state/guardian-pc-bridge/workspace/p127
O=$PI5/p129_usb_sole_owner; T=$PI5/p130_aga_picture; K=$T/emu68; U=$H/Downloads/EMU68AGA_PI5_P130_AGA_PICTURE_20261225; P9=$H/Downloads/EMU68AGA_PI5_P129_USB_SOLE_OWNER_20261225
mkdir -p $T $U/source $U/BOOT; [ -d $K ] || rsync -a --exclude='build*' $O/emu68/ $K/
for l in chipset119 chipset122 stormaga_upstream_adapter; do [ -e $T/$l ] || ln -s ../$l $T/$l; done
cp $PI5/p128_usb_h6_fixes/P127_LE_USB.bin $T/
tar xzf $W/p130_src.tgz -C $U/source; cp $W/p130_build.sh $U/source/
python3 -I $U/source/p130_patch.py $K $O/emu68 $U/source
grep -q "$T/P127_LE_USB.bin" $K/src/stormaga/stormaga_usb_worker_p31.c
cd $U; diff -ruN -x 'build*' $O/emu68/src $K/src > P129_TO_P130.diff || true
rm -f $K/build-p130/CMakeCache.txt
cmake -G Ninja -S $K -B $K/build-p130 -DCMAKE_TOOLCHAIN_FILE=$K/toolchains/aarch64-linux-gnu.cmake -DCMAKE_BUILD_TYPE=Release -DVARIANT=stormaga -DTARGET=bcm2712 -DFRF_PI5_PI4_BOOT_PARITY=ON -DFRF_PI5_P40_DIAG=OFF -DFRF_PI5_P43_USB_DIAG=OFF -DFRF_PI5_P44_RTG=OFF -DFRF_PI5_PI4_RTG_BACKEND=OFF > CONFIGURE.log 2>&1 || { tail -8 CONFIGURE.log; exit 1; }
ninja -C $K/build-p130 > BUILD.log 2>&1 || { grep -E 'error|FAILED|undefined' BUILD.log | cut -c1-240 | head; echo BUILD_FAILED; exit 1; }
IMG=BOOT/emu68-pi5-p130-aga-picture-TEST.img; cp $K/build-p130/Emu68.img $IMG; cp -r $P9/AMIGA $U/
cp $U/source/README.txt $U/README.txt
sha256sum $IMG | tee SHA256.txt
python3 -I -c "import sys;a=open(sys.argv[1],'rb').read();b=open(sys.argv[2],'rb').read();print('SIZE',len(a),'WORKER',a.count(b),'P130',a.count(b'P130 AGA PICTURE'),'P129',a.count(b'P129 USB'),'NODE',a.count(b'bcm2712-xhci'))" $IMG $T/P127_LE_USB.bin
aarch64-linux-gnu-nm $K/build-p130/Emu68.elf | grep -E 'p130_(slice|row|begin)' | cut -c18-; aarch64-linux-gnu-nm -n $K/build-p130/Emu68.elf | grep -E ' _end$| __bootstrap_end| _bss_end' | head -3
echo P130_BUILD_OK
