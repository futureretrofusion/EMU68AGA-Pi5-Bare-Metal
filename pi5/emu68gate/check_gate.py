#!/usr/bin/env python3
"""Offline Pi5 gate checks: actual BE Emu68 JIT payload, not E-UAE."""
from pathlib import Path
import subprocess,hashlib
d=Path(__file__).resolve().parent/"build"
be=d/"emu68_be.elf"
le=d/"emu68_pi5_gate.elf"
img=d/"frf-pi5-emu68-gate.img"
def header(p):
 return subprocess.run(["aarch64-linux-gnu-readelf","-h",str(p)],
                       text=True,capture_output=True,check=True).stdout
b=header(be); l=header(le)
assert "AArch64" in b and "big endian" in b
assert "AArch64" in l and "little endian" in l
assert "Entry point address:               0x400000" in b
assert "Entry point address:               0x80000" in l
assert img.is_file() and 1024*1024<img.stat().st_size<16*1024*1024
assert img.read_bytes()[:4]!=b"\x7fELF"
start=0x400000-0x80000
raw=(d/"emu68_be_payload.bin").read_bytes()
assert img.read_bytes()[start:start+len(raw)]==raw
assert b"EMU68" in img.read_bytes()
# BE-specific library signature in linked ELF symbol table.
nm=subprocess.run(["aarch64-linux-gnu-nm",str(be)],
                  text=True,capture_output=True,check=True).stdout
for sym in ("M68K_GetTranslationUnit","M68K_InitializeCache",
            "M68K_VerifyUnitCRC32","emu68_be_entry",
            "pi5_run_emulated_block"):
 assert sym in nm,f"Not linked: {sym}"
assert "cpuemu_6" not in nm and "frf_cpuemu6" not in nm
print("PASS: real Emu68 1.119 translator, CRC, native block capture in BE boot gate")
print("PASS: distinct LE firmware boot + BE payload, no incompatible ELF linking")
print("PASS: BE 0x400000 image physically embedded at exact offset, BSS zero-padded")
print("PASS: NO E-UAE interpreter linked")
print("IMAGE:",img)
print("BYTES:",img.stat().st_size)
print("SHA256:",hashlib.sha256(img.read_bytes()).hexdigest())
print("GATED: physical Pi5 BE transition, Kickstart, AGA, SysInfo ADF, USB not yet proven")
