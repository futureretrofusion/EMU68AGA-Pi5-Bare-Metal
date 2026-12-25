#!/bin/bash
# P129 = P128 + the two RP1 USB controllers are no longer offered to the Amiga side. No SD writes, no publishing.
set -e
H=/home/user; PI5=$H/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5; W=$H/.local/state/guardian-pc-bridge/workspace/p127
O=$PI5/p128_usb_h6_fixes; T=$PI5/p129_usb_sole_owner; K=$T/emu68; U=$H/Downloads/EMU68AGA_PI5_P129_USB_SOLE_OWNER_20261225; P8=$H/Downloads/EMU68AGA_PI5_P128_USB_H6_FIXES_20261225
mkdir -p $T $U/source $U/BOOT; [ -d $K ] || rsync -a --exclude='build*' $O/emu68/ $K/
for l in chipset119 chipset122 stormaga_upstream_adapter; do [ -e $T/$l ] || ln -s ../$l $T/$l; done
cp $W/p129_build.sh $U/source/
python3 -I - $K $O/emu68 <<'E'
import sys
from pathlib import Path
K,O=map(Path,sys.argv[1:])
def rep(s,a,b):
    assert s.count(a)==1,(s.count(a),a); return s.replace(a,b)
f='src/aarch64/start.c'; s=(O/f).read_text()
s=rep(s,'                of_node_t *xhci_node = dt_make_node("bcm2712-xhci");\n','''#ifdef STORMAGA
                /* P129: CPU1's USB worker owns both controllers. This node is the only way xhci.device finds them;
                 * a ROM with xhci.device + Neptune in it reset them under the worker. One owner only. */
                of_node_t *xhci_node = (of_node_t *)0;
#else
                of_node_t *xhci_node = dt_make_node("bcm2712-xhci");
#endif
'''); (K/f).write_text(s)
f='src/stormaga/stormaga_hdmi_pi5.c'; s=(O/f).read_text(); (K/f).write_text(rep(s,'P128 USB AND H6 FIXES','P129 USB SOLE OWNER')); print('P129_PATCH_OK')
E
cd $U; diff -ru -x 'build*' $O/emu68/src $K/src > P128_TO_P129.diff || true
rm -f $K/build-p129/CMakeCache.txt
cmake -G Ninja -S $K -B $K/build-p129 -DCMAKE_TOOLCHAIN_FILE=$K/toolchains/aarch64-linux-gnu.cmake -DCMAKE_BUILD_TYPE=Release -DVARIANT=stormaga -DTARGET=bcm2712 -DFRF_PI5_PI4_BOOT_PARITY=ON -DFRF_PI5_P40_DIAG=OFF -DFRF_PI5_P43_USB_DIAG=OFF -DFRF_PI5_P44_RTG=OFF -DFRF_PI5_PI4_RTG_BACKEND=OFF > CONFIGURE.log 2>&1 || { tail -8 CONFIGURE.log; exit 1; }
ninja -C $K/build-p129 > BUILD.log 2>&1 || { grep -E 'error|FAILED|undefined' BUILD.log | cut -c1-220 | head; echo BUILD_FAILED; exit 1; }
IMG=BOOT/emu68-pi5-p129-usb-sole-owner-TEST.img; cp $K/build-p129/Emu68.img $IMG; cp -r $P8/AMIGA $U/
sed -e 's/P128 USB PLUG AND PLAY + H6 FIXES/P129 USB SOLE OWNER (P128 + ROM conflict fix)/' -e 's/emu68-pi5-p128-usb-h6-fixes-TEST/emu68-pi5-p129-usb-sole-owner-TEST/' -e 's/^Rollback: P127/Rollback: P128, P127/' $P8/README.txt > README.txt
echo "P129     Amiga-side xhci.device / Neptune / Poseidon can no longer open the USB ports; the kernel owns them." >> README.txt
sha256sum $IMG | tee SHA256.txt
python3 -I -c "import sys;a=open(sys.argv[1],'rb').read();b=open(sys.argv[2],'rb').read();print('SIZE',len(a),'WORKER',a.count(b),'P129',a.count(b'P129 USB SOLE'),'NODE',a.count(b'bcm2712-xhci'))" $IMG $O/P127_LE_USB.bin
echo P129_BUILD_OK
