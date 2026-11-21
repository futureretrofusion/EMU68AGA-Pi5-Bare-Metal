#!/usr/bin/env python3
"""Detect incompatible AArch64 JIT and bare-metal boot data endianness."""
from pathlib import Path
import argparse
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
JIT = ROOT / "pi5/jit/build/M68k_Translator.o"
BOOT = ROOT / "pi5/boot/build/frf-pi5-diag.elf"

def endian(path):
    result = subprocess.run(["aarch64-linux-gnu-readelf", "-h", str(path)],
                            capture_output=True, text=True, check=True)
    if "Machine:                           AArch64" not in result.stdout:
        raise ValueError(f"Not AArch64: {path}")
    for line in result.stdout.splitlines():
        if "Data:" in line:
            if "big endian" in line:
                return "BE"
            if "little endian" in line:
                return "LE"
    raise ValueError(f"Cannot find data endian: {path}")

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--require-compatible", action="store_true")
    args = p.parse_args()
    j, b = endian(JIT), endian(BOOT)
    print(f"Emu68 JIT: {j}, Pi5 diagnostic: {b}")
    if j != b:
        print("GATED: cannot directly link BE Emu68 JIT into LE UART diagnostic.")
        if args.require_compatible:
            return 1
        return 0
    print("Endianness matches; ABI/MMU and hardware checks are still required.")
    return 0

if __name__ == "__main__":
    sys.exit(main())
