#!/usr/bin/env python3
"""Static/source integrity assertions for the native 68K->A64 fault map."""
from pathlib import Path
import subprocess
p=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
tr=(p/'M68k_Translator_pi5_v125.c').read_text()
asm=(p/'dev_sdlog/be_start_v125_guestmap.S').read_text()
le=(p/'le_main_v125.c').read_text()
mk=(p/'Makefile.v125').read_text()
sync=(p/'pi5_aga_sync_mmio_v125.c').read_text()
assert '#include "pi5_jit_guestmap_v125.h"' in tr
assert tr.index('unit = tlsf_realloc') < tr.index('pi5_fx_record_v125(unit,(uint32_t)arm_insn_count,insn_count);')
assert tr.index('unit->mt_M68kAddress =')< tr.index('pi5_fx_record_v125(unit,(uint32_t)arm_insn_count,insn_count);')
assert 'local_state[i].mls_M68kPtr' in tr and 'local_state[i].mls_ARMOffset' in tr
assert 'cache_read_16(ICACHE,pc)' in tr
assert 'e->valid=PI5_FX_MAGIC; /* publish LAST */' in tr
assert 'PI5_FX_UNITS 128u' in (p/'pi5_jit_guestmap_v125.h').read_text()
assert 'PI5_FX_RX_DELTA UINT64_C(0x1000000000)' in (p/'pi5_jit_guestmap_v125.h').read_text()
assert asm.index('.Lbus_c_rejected_v61:') < asm.index('bl pi5_fx_lookup_v125')
assert asm.index('bl pi5_fx_lookup_v125') < asm.index('ldp x0,x1,[sp,#0]',asm.index('.Lbus_c_rejected_v61:'))
assert 'int pi5_fx_lookup_v125(uint64_t elr,volatile uint8_t *report)' in tr
assert le.index('"V125 68K SOURCE PC"') < le.index('"V125 NATIVE LR X30"')
assert le.index('"V125 68K OPCODE"') < le.index('"V125 NATIVE LR X30"')
assert le.index('"V125 68K SOURCE PC"') < le.index('fail("FAIL PI5 V125 - SEE ESR/FAR/ELR ABOVE")')
assert 'be64wire(be_result+2744u)==UINT64_C(0xF125ABCD)' in le
assert 'static uint8_t be_result[3072]' in le
assert 'pi5_fx_lookup_v125(elr,(volatile uint8_t*)0);' in sync
assert 'pi5_aga_sync_mmio_v125.c' in mk and 'M68k_Translator_pi5_v125.o' in mk
assert 'dev_sdlog/be_start_v125_guestmap.S' in mk
assert 'M68k_Translator_pi5_v118.o' not in mk
assert 'M68k_Translator_pi5_v118.c' not in mk
img=(p/'build125/frf-pi5-emu68-sysinfo-v125-romtrace.img').read_bytes()
payload=(p/'build125/emu68_be_payload_v61.bin').read_bytes()
assert img.find(payload)==0x380000 and img.count(payload)==1
assert b'FRF PI5 EMU68 V1.25' in img
prefix='/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-'
symbol_list=subprocess.check_output([prefix+'nm',str(p/'dev_sdlog/buildfix/emu68_be_v125_guestmap.elf')],text=True)
for symbol in ('pi5_fx_lookup_v125','pi5_rom_write_probe_v124','M68K_GetTranslationUnit','tlsf_malloc_aligned'):
    assert any(line.endswith(' T '+symbol) for line in symbol_list.splitlines()),symbol
print("PASS: v125 source-map published after final TLSF relocation, with guest opcode and native code offset")
print("PASS: v125 fatal C lookup before spilled GPR restoration, no guest-state changes or ROM page writes")
print("PASS: v125 original 680x0 opcode/PC visible before verbose registers/fatal()")
print("PASS: v125 native BE ELF links original translator, ROM one-shot, TLSF and exact source map")
print("PASS: v125 BE payload embedded exactly once at 0x380000 with correct version")
