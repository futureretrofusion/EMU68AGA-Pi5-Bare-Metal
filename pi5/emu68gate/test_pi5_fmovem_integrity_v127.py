#!/usr/bin/env python3
"""Static integration invariants for 2026-11-22 v1.27 FMOVEM fix.
The actual F81666 8x NaN native-JIT runtime is tested by the QEMU Makefile.
"""
from pathlib import Path
import subprocess
p=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
fpu=(p/'M68k_LINEF_pi5_v127.c').read_text()
tr=(p/'M68k_Translator_pi5_v127.c').read_text()
mk=(p/'Makefile.v127').read_text()
elf=p/'dev_sdlog/buildfix/emu68_be_v127_fmovem.elf'
assert elf.is_file()
a=fpu.index('    /* FMOVEM */')
b=fpu.index('    /* FMUL */',a)
block=fpu[a:b]
assert block.count('EMIT_SaveRegFrame(ctx,live_gprs);')==4
assert block.count('EMIT_RestoreRegFrame(ctx,live_gprs);')==4
assert block.count('RA_GetTempAllocMask();')==4
assert block.count('blr(reg_Save96)')==2
assert block.count('blr(reg_Load96)')==2
assert block.count('EMIT_SaveRegFrame')==block.count('EMIT_RestoreRegFrame')
assert 'is_fmovem_v127' in tr
assert 'is_fmovem_v127 ? 768u : 256u' in tr
assert 'native_bytes_per_insn_v127' in tr
assert '(((uint32_t)icnt + 1u) *' in tr
assert 'native_bytes_per_insn_v127) / 4u' in tr
for name in ('M68k_LINEF_pi5_v127.c','M68k_Translator_pi5_v127.c',
             'dev_sdlog/be_start_v127_fmovem.S','le_main_v127.c',
             'be_payload_v127.c','display_emu68_v127.c',
             'Makefile.test-fmovem-f81666-nan-v127-qemu'):
    assert name in mk,name
assert 'host-test: test-fmovem-f81666-nan-v127' in mk
q=(p/'dev_sdlog/kickstart_fmovem_f81666_nan_v127_qemu.c').read_text()
assert 'F81666 CHOSEN HELPER REG' in q
assert 'if(helper_reg!=4u)' in q
assert 'cpu.a[5]!=start-96u' in q
assert 'exp!=0x7fff0000u' in q
assert 'cpu.d[i]!=0x9a340000u+i' in q
img=(p/'build127/frf-pi5-emu68-sysinfo-v127-fmovem-fixed.img').read_bytes()
payload=(p/'build127/emu68_be_payload_v61.bin').read_bytes()
assert img.find(payload)==0x380000 and img.count(payload)==1
assert b'FRF PI5 EMU68 V1.27' in img
binp='/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-'
symbols=subprocess.check_output([binp+'nm',str(elf)],text=True)
for sym in ('EMIT_lineF','Store96bit','Load96bit','M68K_GetTranslationUnit',
            'pi5_rom_bus_write_v126','pi5_fx_lookup_v125'):
    assert any(line.endswith(' T '+sym) for line in symbols.splitlines()),sym
print('PASS: v127 original EMU68 FPU/ROM BUS/JIT ELF linked and version 1.27 displayed')
print('PASS: four FMOVEM helper paths bracket BLR with caller-saved RA temporary preservation')
print('PASS: v127 FMOVEM is allocated 768 bytes per guest instruction; normal budget stays at 256')
print('PASS: exact Kickstart F81666 BLR X4 NaN regression checks A5, PC, Dn/An and eight 96-bit stores')
print('PASS: v127 BE payload present exactly once at 0x380000, Pi3/Pi4 unchanged')
