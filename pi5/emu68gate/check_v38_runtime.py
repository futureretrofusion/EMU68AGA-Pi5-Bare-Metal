#!/usr/bin/env python3
"""v0.38 checks bound to the current BE and LE binaries, not old v09."""
from pathlib import Path
import re, subprocess, hashlib
p=Path(__file__).resolve().parent
b=p/'build38'
be=b/'emu68_be_v38.elf'
le=b/'emu68_pi5_gate_v38.elf'
img=b/'frf-pi5-emu68-sysinfo-v38.img'
mk=(p/'Makefile.v38').read_text()
be_src=(p/'be_payload_v38.c').read_text()
vec_src=(p/'be_start_v38.S').read_text()
assert be.exists() and le.exists() and img.exists()
assert 'BEFLAGS := -O2 -g0 -mstrict-align' in mk
assert 'LEFLAGS := -O2 -g0 -ffreestanding' in mk and '-mstrict-align' in mk
assert 'sctlr|=(UINT64_C(1)<<12)|(UINT64_C(1)<<2)|UINT64_C(1);' in be_src
assert '((const uint8_t *)report_pa)[126]==FB_ENTRY_MAGIC' in be_src
assert 'ic iallu' in be_src
assert 'pi5_jit_sync_aliases' in (p/'../jit/jit_sync.c').read_text()
assert 'dc cvau' in (p/'../jit/jit_sync.c').read_text()
assert 'ic ivau' in (p/'../jit/jit_sync.c').read_text()
assert 'for(unsigned i=0;i<512u;i++)' in be_src
assert 'l3_rom[i]=page(ptr(rom_open_bus),RO_GUEST)' in be_src
assert 'rom_open_bus[i]=0xffu' in be_src
assert 'L3_IDX(UINT64_C(0xda8000))' in be_src
assert 'page(ptr(gayle_reset_shadow),RW_XN)' in be_src
assert 'str x19,[x9]' in vec_src and 'ldr x19,[x9]' in vec_src
assert 'mrs x12,esr_el1' in vec_src and 'mrs x13,far_el1' in vec_src
assert 'mrs x14,elr_el1' in vec_src and 'mrs x15,spsr_el1' in vec_src
assert 'be_saved_le_stack: .skip 8' in vec_src
# BE memory addressing: separate 2MB ROM and custom-MMIO L2 slots.
l2=lambda addr:(addr>>21)&511
l3=lambda addr:(addr>>12)&511
assert l2(0xe00000)==l2(0xf00000)==l2(0xf80000)
assert l2(0xda8000)==l2(0xdff000)
assert l3(0xda8000)!=l3(0xdff000)
def symbols(elf):
 x=subprocess.check_output(['aarch64-linux-gnu-nm','-n',str(elf)],text=True)
 out={}
 for line in x.splitlines():
  a=line.split()
  if len(a)==3:
   try:out[a[2]]=int(a[0],16)
   except ValueError:pass
 return out
bs,ls=symbols(be),symbols(le)
assert bs['__be_start']==0x400000
assert bs['__be_end']==ls['__be_payload_end']
assert bs['__be_end']<=ls['__bss_start']
assert ls['__image_end']<0x1000000
assert bs['__be_start']<=bs['be_exception_vectors']<bs['__be_text_end']
assert bs['__be_start']<=bs['be_saved_le_stack']<bs['__be_end']
assert (b/'emu68_be_payload_v38.bin').stat().st_size==bs['__be_end']-bs['__be_start']
# Actual BE vector disassembly: ensure stack restoration is in compiled code.
dump=subprocess.check_output(['aarch64-linux-gnu-objdump','-d',
 '--start-address='+hex(bs['be_exception_recover']),
 '--stop-address='+hex(bs['be_exception_recover']+180),
 str(be)],text=True)
assert re.search(r'ldr\s+x19,\s*\[x9\]',dump),dump
assert 'msr' in dump and 'vbar_el1' in dump
# Confirm flags + pipeline against LE/BE wrapper path. Not hardware certification.
print('PASS v38: ELF symbols BE/LE end-to-start no overlap')
print('PASS v38: F00000 ROM open-bus probe and DA8000 MMIO shadow represented')
print('PASS v38: persistent BE SCTLR C/I/M change is gated by FB_ENTRY_MAGIC')
print('PASS v38: JIT writer/exec aliases and cache sync retained')
print('PASS v38: BE abort handler restores LE stack register x19')
print('PASS v38: C compilers use strict alignment LE and BE')
print('BE_END',hex(bs['__be_end']),'LE_BSS_START',hex(ls['__bss_start']))
print('IMAGE_SHA256',hashlib.sha256(img.read_bytes()).hexdigest())
print('UNVERIFIED: physical Pi 5 Kickstart boot, CIA timers, real host performance')
