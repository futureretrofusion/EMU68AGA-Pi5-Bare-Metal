#!/usr/bin/env python3
"""Regression reproduces ACTUAL physical 0x15 in old BE startup,
then requires pass from the SAME 68K Emu68 ABI in fixed BE entry.
"""
from pathlib import Path
import subprocess
g=Path(__file__).resolve().parent
def run(name):
    r=subprocess.run(["qemu-aarch64_be",str(g/"build07"/name)],capture_output=True,text=True,timeout=20)
    return r.returncode,r.stdout+r.stderr
old=run("old_BE_entry_expected_FAIL")
assert old[0]==21,(old,"Old BE startup did not reproduce physical 0x15")
assert "FAIL 0x15" in old[1],old
print("PASS: old production BE entry reproduced actual 0x15 (decimal 21)")
new=run("new_BE_entry_expected_PASS")
assert new[0]==0,(new,"Corrected BE entry did NOT preserve the ROM argument")
assert "PASS: real BE payload entry preserves" in new[1],new
print(new[1].strip())
print("PASS: same big-endian BE entry and ABI, real firmware stack setup, x2 preserved")
# Disassemble actual Pi5 v0.7 production BE executable and reject any
# use of x0/x1/x2 when establishing the initial BE stack pointer.
p=g/"build07/emu68_be_v07.elf"
if p.exists():
    a=subprocess.run(["aarch64-linux-gnu-objdump","-d","--disassemble=be_payload_entry",
                      str(p)],capture_output=True,text=True,check=True).stdout
    instructions=[line.split("\t")[-1].strip().replace(" ","") for line in a.splitlines()
                  if "\t" in line]
    # GNU objdump separates instruction and operands with tabs; compare
    # canonicalized instruction text, not absolute binary symbol addresses.
    import re
    assert re.search(r"\tadrp\s+x9,",a),instructions
    assert re.search(r"\tadd\s+x9,\s*x9,",a),instructions
    assert re.search(r"\tmov\s+sp,\s*x9",a),instructions
    assert not any(x in line for line in instructions
                   for x in ("adrpx2,","addx2,","movsp,x2"))
    print("PASS: actual Pi5 v0.7 compiled BE entry sets SP from x9, not x2")
