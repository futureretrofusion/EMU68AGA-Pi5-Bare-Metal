#!/bin/bash
# P127: Pi 5 USB plug and play. New folders only. No SD writes, no publishing.
set -e
H=/home/user; PI5=$H/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5; W=$H/.local/state/guardian-pc-bridge/workspace/p127
GATE=$PI5/emu68gate; B19=$GATE/buildP19; P32=$H/Downloads/EMU68AGA_PI5_P32_USB_INTEGER_SCALING_20261213
O=$PI5/p126_demo_timing; T=$PI5/p127_usb_plug_and_play; K=$T/emu68; U=$H/Downloads/EMU68AGA_PI5_P127_USB_PLUG_AND_PLAY_20261225
mkdir -p $T $U/source $U/obj; [ -d $K ] || rsync -a --exclude='build*' $O/emu68/ $K/
for l in chipset119 chipset122 stormaga_upstream_adapter; do [ -e $T/$l ] || ln -s ../$l $T/$l; done
tar xzf $W/p127_src.tgz -C $U/source; cd $U/source
G=aarch64-linux-gnu
CF="-c -O2 -mstrict-align -ffreestanding -fno-builtin -fno-stack-protector -fno-PIE -fno-PIC -mgeneral-regs-only -mno-outline-atomics -Wall -Wextra"
PO=""
for f in u_xhci u_core h6_pad pad/*.c; do f=${f%.c}; $G-gcc $CF -Iinc -I. -Ipad $f.c -o ../obj/$(basename $f).o; PO="$PO $(basename $f).o"; done
$G-gcc $CF -Iinc -I. -Ipad -I$GATE -I$GATE/usb_pi4_native_v137 u_main.c -o ../obj/u_main.o
$G-gcc -c u_entry.S -o ../obj/u_entry.o
cd ../obj
$G-gcc -nostdlib -no-pie -Wl,--build-id=none -Wl,-T,$P32/pi5_usb_core1_link.ld -Wl,-Map=P127_LE_USB.map $P32/usb_bootstrap.o u_entry.o u_main.o $PO $B19/le_native_usb_fdt.o $B19/le_rp1_usb.o $B19/le_rp1_fdt.o $B19/le_runtime.o -o P127_LE_USB.elf 2> ../LINK.log || { cut -c1-200 ../LINK.log | head -25; echo LINK_FAILED; exit 1; }
$G-objcopy -O binary P127_LE_USB.elf P127_LE_USB.bin
sym(){ $G-nm P127_LE_USB.elf | awk -v s=$1 '$3==s{print "0x"substr($1,9)}'; }
BS=$(sym __frf_usb_bss_begin); BE=$(sym __frf_usb_bss_end); EN=$(sym pi5_usb_native_core1_entry_v137); SZ=$(stat -c %s P127_LE_USB.bin)
echo "ENTRY=$EN BSS=$BS..$BE BIN=$SZ"
[ $((EN)) -eq $((0x02200800)) ] || { echo ENTRY_MOVED; exit 1; }
[ $((BE)) -le $((0x02500000)) ] && [ $((0x02200000+SZ)) -le $((BS)) ] || { echo LAYOUT_BAD; exit 1; }
python3 -I $U/source/p127_patch.py $K $O/emu68 $U/source
cat > $K/src/stormaga/frf_usb_worker_layout_p102.h <<EOF
/* P127 source-linked LE worker, ELF-verified layout */
#ifndef FRF_USB_WORKER_LAYOUT_P102_H
#define FRF_USB_WORKER_LAYOUT_P102_H
#define LE_USB_PA_BSS_START UINT64_C($BS)
#define LE_USB_PA_BSS_END UINT64_C($BE)
#define LE_USB_WORKER_BUILD_SIZE UINT32_C($SZ)
#endif
EOF
cp P127_LE_USB.bin $T/; grep -q "$T/P127_LE_USB.bin" $K/src/stormaga/stormaga_usb_worker_p31.c || { echo INCBIN_PATH_BAD; exit 1; }
cd $U; diff -ru -x 'build*' $O/emu68/src $K/src > P126_TO_P127.diff || true
rm -f $K/build-p127/CMakeCache.txt
cmake -G Ninja -S $K -B $K/build-p127 -DCMAKE_TOOLCHAIN_FILE=$K/toolchains/aarch64-linux-gnu.cmake -DCMAKE_BUILD_TYPE=Release -DVARIANT=stormaga -DTARGET=bcm2712 -DFRF_PI5_PI4_BOOT_PARITY=ON -DFRF_PI5_P40_DIAG=OFF -DFRF_PI5_P43_USB_DIAG=OFF -DFRF_PI5_P44_RTG=OFF -DFRF_PI5_PI4_RTG_BACKEND=OFF > CONFIGURE.log 2>&1 || { tail -8 CONFIGURE.log; exit 1; }
ninja -C $K/build-p127 > BUILD.log 2>&1 || { grep -E 'error|FAILED|undefined' BUILD.log | cut -c1-220 | head -20; echo BUILD_FAILED; exit 1; }
IMG=emu68-pi5-p127-usb-plug-and-play-TEST.img; cp $K/build-p127/Emu68.img $IMG; sha256sum $IMG obj/P127_LE_USB.bin | tee SHA256.txt
python3 -I -c "import sys;a=open(sys.argv[1],'rb').read();b=open(sys.argv[2],'rb').read();print('SIZE',len(a),'WORKER',a.count(b),'BANNER',a.count(b'P127 USB PLUG'),'OLD',a.count(b'P126 DEMO TIMING'))" $IMG obj/P127_LE_USB.bin
$G-nm -n $K/build-p127/Emu68.elf | grep -A6 -i 'boards_start' | head -8
grep warning BUILD.log | grep -E 'stormaga_protocol|frum|hdmi_pi5|worker' | cut -c1-200 | sort -u | head
echo P127_BUILD_OK
