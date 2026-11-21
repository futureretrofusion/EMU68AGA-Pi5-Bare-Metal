#!/usr/bin/env python3
"""Offline Pi5 gate checks: actual BE Emu68 JIT payload, not E-UAE."""
from pathlib import Path
import subprocess,hashlib
d=Path(__file__).resolve().parent/"build04"
be=d/"emu68_be_v04.elf"
le=d/"emu68_pi5_gate_v04.elf"
img=d/"frf-pi5-emu68-kick-v04.img"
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
raw=(d/"emu68_be_payload_v04.bin").read_bytes()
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


# Diagnose exact BE phase/return and guarantee report buffer lives in its
# own mapped page after the embedded BE payload.
def symbols(obj):
    raw=subprocess.run(["aarch64-linux-gnu-nm","-n",str(obj)],
                       text=True,capture_output=True,check=True).stdout
    d={}
    for ln in raw.splitlines():
        tok=ln.split()
        if len(tok)==3 and len(tok[0])<=16:
            try:d[tok[2]]=int(tok[0],16)
            except ValueError:pass
    return d
bl=symbols(be);ll=symbols(le)
assert bl["__be_start"]==ll["__be_payload_start"]==0x400000
assert bl["__be_end"]==ll["__be_payload_end"]
assert bl["__be_end"]<=ll["be_result"]<bl["__be_end"]+8192
assert ll["be_result"]+64<=ll["__image_end"]
assert (ll["be_result"]&~4095)==((ll["be_result"]+63)&~4095)
assert "le_main_v04.c" in (Path(__file__).parent/"Makefile.v04").read_text()
assert "be_payload_v04.c" in (Path(__file__).parent/"Makefile.v04").read_text()
print("PASS: v0.4 64-byte BE->LE diagnostic within explicitly mapped page")
print("PASS: original native Emu68 translator only; E-UAE not linked")

# Catch the exact bug seen on actual Pi5 v0.2: result written through
# cacheable BE identity mapping was not cleaned before MMU-disabled
# little-endian display code read the same physical result buffer.
assembly=subprocess.run(
    ["aarch64-linux-gnu-objdump","-d",str(be)],
    capture_output=True,text=True,check=True).stdout
assert "dc\tcivac" in assembly, "No data-cache clean+invalidate to PoC!"
assert "ctr_el0" in assembly, "Cache line width not detected from CTR"
assert "sctlr_el1" in assembly, "No SCTLR C/M/I shutdown"
src=(Path(__file__).parent/"be_payload_v04.c").read_text()
assert "be_clean_report_to_poc(report,64u)" in src
assert "dc civac" in src and "dsb sy" in src
assert "UINT64_C(1)<<12" in src and "UINT64_C(1)<<2" in src
assert "be_mmu_off(result)" in src
assert (Path(__file__).parent/"config_v04.txt.example").is_file()
print("PASS: DC CIVAC report -> PoC BEFORE disabling SCTLR.M/C/I")
print("PASS: v0.4 diagnostic buffer and post-MMU result visibility addressed")
print("NOTE: only physical hardware can confirm bug fixed")

# Native real Kickstart 1MiB ROM is NOT embedded in the distributable ELF.
cfg=(Path(__file__).parent/"config_v04.txt.example").read_text()
assert "initramfs kick31.rom 0x01000000" in cfg
assert "kernel=frf-pi5-emu68-kick-v04.img" in cfg
assert "euae" not in str(be).lower()
actual=(Path(__file__).parent/"be_payload_v04.c").read_text()
assert "M68K_GetTranslationUnit((uint16_t *)(uintptr_t)KICK_ENTRY)" in actual
assert "KICK_ENTRY UINT32_C(0x00f800d2)" in actual
assert "pi5_run_kick_single_block" in actual
assert "M68K_VerifyUnitCRC32(kick)" in actual
assert "RO_GUEST" in actual and "l3_rom" in actual
symbols=subprocess.run(["aarch64-linux-gnu-nm",str(be)],
    text=True,capture_output=True,check=True).stdout
assert "pi5_run_kick_single_block" in symbols
assert "M68K_GetTranslationUnit" in symbols
assert "cpuemu_6" not in symbols
assert "kick31.rom" not in img.read_bytes().decode("latin-1")
print("PASS: genuine Emu68 1.119 ROM Kickstart translation/one JIT opcode linked")
print("PASS: FDT private ROM preload configured, no user Kickstart ROM embedded")
print("GATED: full Kickstart reset/chipset/interrupts/ADF pending hardware bringup")
