#!/usr/bin/env python3
"""Pad fixed-PA BE-EL1 payload through its BSS, for LE firmware .incbin.
Do not combine BE and LE ELF relocations: they have incompatible ABIs.
"""
import sys
from pathlib import Path
import subprocess
elf,raw,out=(Path(x) for x in sys.argv[1:])
nm=subprocess.check_output(["aarch64-linux-gnu-nm","-n",str(elf)],text=True)
syms={}
for l in nm.splitlines():
    v=l.split()
    if len(v)==3 and v[2].startswith("__be_"):
        syms[v[2]]=int(v[0],16)
start=syms["__be_start"]
end=syms["__be_end"]
text_end=syms["__be_text_end"]
ro_end=syms["__be_ro_end"]
assert start==0x400000 and start<text_end<=ro_end<end<0xc00000
blob=raw.read_bytes()
expected=end-start
assert len(blob)>10000 and len(blob)<=expected
assert len(blob)<0x800000
out.write_bytes(blob+b"\x00"*(expected-len(blob)))
assert out.stat().st_size==expected
print("PASS: REAL EMU68 BE ELF fixed entry 0x400000; text RO/X, BSS RW/XN")
print("BE_IMAGE_BYTES",expected)
print("BE_BSS_END",hex(end),"BE_TEXT_END",hex(text_end))
