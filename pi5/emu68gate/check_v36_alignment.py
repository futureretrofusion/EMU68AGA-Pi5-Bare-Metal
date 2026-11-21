#!/usr/bin/env python3
"""Prevent regression of Pi5 v0.35 MMU-off unaligned load at ELR 0x818B0."""
from pathlib import Path
import subprocess,re
folder=Path(__file__).resolve().parent
bad=folder/'build35/emu68_pi5_gate_v35.elf'
good=folder/'build36/emu68_pi5_gate_v36.elf'
assert bad.exists() and good.exists()
def dump(elf):
    return subprocess.check_output([
        'aarch64-linux-gnu-objdump','-d',
        '--start-address=0x81890','--stop-address=0x818c0',str(elf)],text=True)
prior=dump(bad)
current=dump(good)
assert re.search(r'818b0:\s+f840c001\s+ldur\s+x1,\s*\[x0,\s*#12\]',prior), prior
assert re.search(r'818b0:\s+b9400c01\s+ldr\s+w1,\s*\[x0,\s*#12\]',current), current
assert re.search(r'818b8:\s+b9401001\s+ldr\s+w1,\s*\[x0,\s*#16\]',current), current
assert '-mstrict-align' in (folder/'Makefile.v36').read_text()
assert 'const volatile struct pi5_hdmi_fb *f=' in (folder/'le_main_v36.c').read_text()
print('PASS: exact v0.35 ELR 0x818B0 LDUR 64-bit unaligned instruction removed')
print('PASS: v0.36 uses separate aligned 32-bit framebuffer width and height reads')
print('PASS: v0.36 LE build enforces -mstrict-align')
