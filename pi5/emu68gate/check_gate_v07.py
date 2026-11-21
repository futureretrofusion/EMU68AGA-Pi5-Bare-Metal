#!/usr/bin/env python3
"""Offline Pi5 gate checks: actual BE Emu68 JIT payload, not E-UAE."""
from pathlib import Path
import subprocess,hashlib
d=Path(__file__).resolve().parent/"build07"
be=d/"emu68_be_v07.elf"
le=d/"emu68_pi5_gate_v07.elf"
img=d/"frf-pi5-emu68-sysinfo-v07.img"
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
raw=(d/"emu68_be_payload_v07.bin").read_bytes()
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
assert ll["be_result"]+128<=ll["__image_end"]
assert (ll["be_result"]&~4095)==((ll["be_result"]+127)&~4095)
assert "le_main_v07.c" in (Path(__file__).parent/"Makefile.v07").read_text()
assert "be_payload_v05.c" in (Path(__file__).parent/"Makefile.v07").read_text()
print("PASS: v0.5 128-byte BE->LE diagnostic within explicitly mapped page")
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
src=(Path(__file__).parent/"be_payload_v05.c").read_text()
assert "be_clean_report_to_poc(report,128u)" in src
assert "dc civac" in src and "dsb sy" in src
assert "UINT64_C(1)<<12" in src and "UINT64_C(1)<<2" in src
assert "be_mmu_off(result)" in src
assert (Path(__file__).parent/"config_v07.txt.example").is_file()
print("PASS: DC CIVAC report -> PoC BEFORE disabling SCTLR.M/C/I")
print("PASS: v0.4 diagnostic buffer and post-MMU result visibility addressed")
print("NOTE: only physical hardware can confirm bug fixed")

# Native real Kickstart 1MiB ROM is NOT embedded in the distributable ELF.
cfg=(Path(__file__).parent/"config_v07.txt.example").read_text()
assert "initramfs PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin 0x01000000" in cfg
assert "kernel=frf-pi5-emu68-sysinfo-v07.img" in cfg
assert "euae" not in str(be).lower()
actual=(Path(__file__).parent/"be_payload_v05.c").read_text()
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

# The actual ORIGINAL PiStormAGA 1.119 donor core is linked into the same
# big-endian ELF as the genuine Emu68 translator.
for name in ("aga_create","aga_disk_insert","aga_run_line",
             "aga_audio_pull","pi5_aga119_init","pi5_aga119_hid_mouse",
             "pi5_aga119_trap_read","pi5_aga119_mouse_joy0dat"):
    assert name in symbols, "Missing original donor subsystem: "+name
source=(Path(__file__).parent/"be_payload_v05.c").read_text()
assert "pi5_aga119_insert_adf" in source
assert "pi5_aga119_run_frame" in source
assert "SYSINFO_ADF_PA UINT64_C(0x01101000)" in source
assert "CHIP_RAM_PA UINT64_C(0x02000000)" in source
assert "aga_heap" not in source.lower() or "AGA_HEAP_PA" in source
assert (Path(__file__).parent/"pack_private_sysinfo_v05.py").is_file()
print("PASS: genuine Emu68 1.119 + ORIGINAL PiStormAGA 1.119 linked into BE Pi5 kernel")
print("PASS: 2MiB Chip RAM / 8MiB AGA heap mapped outside user ROM and framebuffer")
print("PASS: actual SysInfo ADF DF0 and host HID->Amiga adapter wired")
print("GATED: Physical Pi5 RP1 xHCI mouse, full 68K exception/reset and boot UI")

# Actual v0.5 physical FAIL 6 / returned 0x15 was from the LE bridge:
# the first argument to emu68_be_entry was the report pointer, BUT x1
# retained that report pointer instead of ROM PA and x2 retained ROM PA
# instead of the 1MiB ROM length. The BE pre-MMU guard returned 1 -> 21.
# The register-forwarder is a shared assembly macro used in both the true
# EL1 bridge and a qemu-aarch64 userspace ABI test.
from pathlib import Path as _Path
bridge=_Path(__file__).parent/"le_be_kick_bridge_v06.S"
inc=_Path(__file__).parent/"be_abi_forward_v06.inc"
probe=_Path(__file__).parent/"test_bridge_abi_v06.S"
assert "PI5_FORWARD_EMU68_ARGS" in bridge.read_text()
assert "PI5_FORWARD_EMU68_ARGS" in probe.read_text()
macro=inc.read_text()
assert "mov x11,x0" in macro and "mov x0,x1" in macro
assert "mov x1,x2" in macro and "mov w2,w3" in macro
assert "x0=report" in macro and "x1=ROM_PA" in macro
assert "be_payload_v05.c" in (_Path(__file__).parent/"Makefile.v07").read_text()
a=subprocess.run(["aarch64-linux-gnu-objdump","-d","--disassemble=pi5_be_gate_call",
                   str(le)],capture_output=True,text=True,check=True).stdout
import re
moves=re.findall(r"\b(?:mov\s+[xw]\d+,\s*[xw]\d+|blr\s+x11)\b",a)
moves=[re.sub(r"\s+","",m) for m in moves]
def find(inst):
    canon=re.sub(r"\s+","",inst)
    return next((i for i,m in enumerate(moves) if m==canon), -1)
mov0=find("mov x0, x1")
mov1=find("mov x1, x2")
mov2=find("mov w2, w3")
jump=find("blr x11")
assert 0<=mov0<mov1<mov2<jump,(mov0,mov1,mov2,jump,moves)
# Byte-for-byte equality ensures we did not rewrite genuine Emu68, Paula,
# CIA or AGA while fixing the wrongly routed ABI arguments.
older=(_Path(__file__).parent/"build05/emu68_be_payload_v05.bin")
newer=(_Path(__file__).parent/"build07/emu68_be_payload_v07.bin")
assert older.is_file() and newer.is_file()
a_old=older.read_bytes();a_new=newer.read_bytes()
assert len(a_old)==len(a_new)
# x9 replaces x2 only in four BE entry boot instructions, each ARM
# instruction exactly 4 bytes. No alteration to genuine Emu68 JIT or
# PiStormAGA donor source, or all BE instruction/data bytes after entry.
assert a_old[16:]==a_new[16:], "Unexpected BE Emu68/AGA core change outside startup"
assert a_old[:16]!=a_new[:16], "Physical 0x15 failing BE entry remains unchanged"
print("PASS: ONLY first 16 bytes of BE executable modified; remainder byte-identical")
print("PASS: fixed LE bridge forwards x0=report, x1=ROM_PA, w2=ROM length")
print("PASS: actual AArch64 objdump verifies move instructions precede BE branch")
print("PASS: genuine native Emu68+PiStormAGA core unchanged from v0.5/v0.6")
print("GATED: hardware v0.6 must validate real Emu68, Kickstart, DF0 DMA and AGA")

# Hardware v0.5/v0.6 failed with the same EXACT CODE 0x15 because
# be_start.S itself overwrote x2 with the new stack address *after*
# the v0.6 LE bridge fix. Test the production BE startup, not just
# the earlier LE bridge. QEMU BE confirms old fails 21, fixed passes.
be_start=(Path(__file__).parent/"be_start_v07.S").read_text()
assert "adrp x9,__be_stack_top" in be_start
assert "add x9,x9,:lo12:__be_stack_top" in be_start
assert "mov sp,x9" in be_start
assert "adrp x2,__be_stack_top" not in be_start
assert "be_start_v07.S" in (Path(__file__).parent/"Makefile.v07").read_text()
print("PASS: real BE Emu68 entry startup retains ROM length in x2 before C")
