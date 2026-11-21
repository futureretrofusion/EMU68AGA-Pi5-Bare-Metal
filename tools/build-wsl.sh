#!/bin/bash
# build-wsl.sh - build the AGA-PISTORM kernels the way upstream builds Emu68.
# SPDX-License-Identifier: GPL-2.0-only
#
#   wsl.exe -d Ubuntu-24.04 -- bash /mnt/c/LLM/Projects/AGA-PISTORM/tools/build-wsl.sh
#
# WHY THIS EXISTS
# ---------------
# Emu68 has to be built with the toolchain upstream's CI uses. The Arm
# "aarch64-none-elf" (newlib) one produces a kernel that compiles, links,
# passes every static check - and does not boot. That cost me an entire
# evening of hardware debugging: the damn kernel hung on the Emu68 logo, the
# AGA code was the obvious suspect, and two real but unrelated bugs got found
# and fixed before I questioned the compiler.
#
# The tell was there all along. newlib forced five source patches that
# upstream needs none of:
#
#   cmake/devicetree.cmake   make dtc optional            (dtc is packaged here)
#   external/CMakeLists.txt  __int64_t_defined for PRIx64 (glibc needs nothing)
#   src/math/log2.c          #undef log2, a newlib macro
#   src/support.c            printf -> kprintf shim
#   CMakeLists.txt           EMU68_SKIP_PPC_ROM, no ppc compiler
#
# Five workarounds just to make a build succeed is not friction, it's evidence
# of being in the wrong fucking environment. All five are reverted; none is
# needed here.
#
# Proof: the same commit built here boots; built with none-elf it does not.
# The uncompressed image is 4,239,392 bytes, same as the official release
# (plain beta.1), where the none-elf build was 4,251,680. Fuck that compiler.
#
# ENVIRONMENT (matches .github/workflows/cmake.yml)
#   apt install build-essential ninja-build device-tree-compiler xxd cmake
#   apt install gcc-14-aarch64-linux-gnu g++-14-aarch64-linux-gnu
#   apt install gcc-14-powerpc-linux-gnu g++-14-powerpc-linux-gnu
#   cp /usr/aarch64-linux-gnu/include/gnu/stubs-lp64.h \
#      /usr/aarch64-linux-gnu/include/gnu/stubs-lp64_be.h
#
# NOTE ON THE FIRST WORD OF THE IMAGE
# A kernel starts with an AArch64 unconditional branch, so byte 3 is 0x14. The
# branch OFFSET varies between builds - the official release starts 28000014,
# the WSL beta.1 starts 20000014, both boot. Do not check for an exact first
# word; check that byte 3 is 0x14.
#
# PISTORM16 / PISTORM32-LITE
#   wsl.exe -d Ubuntu-24.04 -- bash /mnt/c/LLM/Projects/AGA-PISTORM/tools/build-wsl.sh ps16
# builds Emu68's "pistorm" variant instead of "pistorm-classic" - one kernel
# for both newer boards, model detected at runtime. A classic kernel cannot
# drive them at all: different CPLD/FPGA protocol, it hangs on the logo. These
# go to dist/ps16, which the PiStorm16 package takes its kernel from; dist/wsl
# holds what the classic package ships and is never written in this mode.
set -e

P=${AGA_PISTORM_ROOT:-/mnt/c/LLM/Projects/AGA-PISTORM}
SRC=$P/third_party/Emu68
OUT=$P/dist/wsl
VARIANT=pistorm-classic
if [ "$1" = "ps16" ]; then
    OUT=$P/dist/ps16
    VARIANT=pistorm
fi
mkdir -p "$OUT"

# Published kernels leave the per-frame measurements out. Test kernel:
#   wsl.exe -d Ubuntu-24.04 -- bash -c "AGA_PROBES=1 bash .../tools/build-wsl.sh"
PROBES=""
[ -n "$AGA_PROBES" ] && PROBES="-DAGA_PROBES=ON" && echo "AGA_PROBES: test kernels, with the per-frame measurements"

for t in aarch64-linux-gnu-gcc-14 powerpc-linux-gnu-gcc-14 dtc ninja cmake; do
    command -v "$t" >/dev/null 2>&1 || { echo "missing: $t (see ENVIRONMENT above)"; exit 1; }
done

build_one () {   # $1 = tag, $2 = extra cmake args, $3 = output filename
    local B=/tmp/aga-build-$1
    rm -rf "$B"
    echo "=== $1: configure ==="
    cmake -S "$SRC" -B "$B" -G Ninja \
          -DCMAKE_BUILD_TYPE=Release -DTARGET=raspi64 -DVARIANT=$VARIANT \
          -DCMAKE_TOOLCHAIN_FILE="$SRC/toolchains/aarch64-linux-gnu.cmake" \
          -DEMU68_SKIP_FIRMWARE=ON $2 \
          > "$OUT/cfg-$1.log" 2>&1 || { echo "CONFIGURE FAILED"; tail -25 "$OUT/cfg-$1.log"; return 1; }
    echo "=== $1: build ==="
    ninja -C "$B" > "$OUT/build-$1.log" 2>&1 \
        || { echo "BUILD FAILED"; grep -E "error|FAILED" "$OUT/build-$1.log" | head -20; return 1; }

    local IMG=$B/Emu68.img.gz
    [ -f "$IMG" ] || { echo "no Emu68.img.gz produced"; return 1; }
    local WORD=$(zcat "$IMG" | head -c 4 | xxd -p)
    [ "${WORD:6:2}" = "14" ] || { echo "  BAD: first word $WORD is not a branch"; return 1; }

    cp -f "$IMG" "$OUT/$3"
    echo "  $3"
    echo "    first word : $WORD"
    echo "    \$VER       : $(zcat "$IMG" | strings -a | grep -m1 'VER:')"
    echo "    size       : $(zcat "$IMG" | wc -c) bytes uncompressed"
}

if [ "$VARIANT" = "pistorm" ]; then
    # Control again: plain 1.1 for the same boards. Hangs too? Then the card's
    # config.txt is the problem, not the AGA code.
    build_one ps16-stock ""                  Emu68-pistorm16-1.1-stock.gz
    build_one ps16-aga   "-DAGA_PISTORM=$P $PROBES"  Emu68-pistorm16-aga.gz
    echo "DONE -> $OUT"
    exit 0
fi

# Plain beta.1, no AGA code. Keep building this: it's the control that says
# whether a boot failure is mine or the environment's.
build_one stock ""                                              Emu68-pistorm-classic-wsl-beta1.gz

build_one aga   "-DAGA_PISTORM=$P $PROBES"                              Emu68-pistorm-classic-aga-wsl.gz

# Pi 3 kernel: same code with the Pi 3 settings compiled in (VideoCore IV
# display lists, MMU chip RAM map, 37 ms audio lead, frame skip). The Pi 4 one
# above leaves them out; each still runs on the other Pi and says so.
build_one aga-pi3 "-DAGA_PISTORM=$P -DAGA_PI3=ON $PROBES"                Emu68-pistorm-classic-aga-pi3-wsl.gz

# AGA_DIAG is a cmake option (declared in CMakeLists.txt next to AGA_PISTORM).
# It used to go in as -DCMAKE_C_FLAGS=-DAGA_DIAG, on the belief that an option
# "silently does nothing". Backwards: Emu68 sets CMAKE_C_FLAGS itself, so the
# value handed in got discarded and the diag kernel came out uninstrumented -
# same uncompressed size as the shipping one, traps_read/traps_write reading 0
# in every measurement taken with it. After changing this, verify:
# `grep AGA_DIAG /tmp/aga-build-diag/build.ninja` must match and the two
# kernels must differ in size.
build_one diag  "-DAGA_PISTORM=$P -DAGA_DIAG=ON"   Emu68-pistorm-classic-diag-wsl.gz

# Bisect build: core 3 never runs the chipset loop; trap path untouched.
# Answers "core 0 or core 3" without a serial console.

# Bisect: skip the mmu_map at 68k address 0. That map is in every
# configuration that fails and absent from the only one that works.

# Bisect: skip the 2MB chip RAM copy, the last substantial step in sandbox
# entry.

# Bisect: traps pass through to the real chipset. Last element common to every
# failure, and the one machine mode also enables from boot.

echo "DONE -> $OUT"
