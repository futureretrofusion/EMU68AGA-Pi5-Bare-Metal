#!/usr/bin/env python3
"""Static invariants for v123 hardware-only guarded JIT alias snapshot."""
from pathlib import Path
import re
import subprocess
p=Path("/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate")
asm=(p/"dev_sdlog/be_start_v123_forensics.S").read_text()
le=(p/"le_main_v123.c").read_text()
be=(p/"be_payload_v122.c").read_text()
assert "movk x9,#0x10,lsl #32" in asm
assert "subs x12,x14,x9" in asm and "cmp x12,#8" in asm
assert "tbnz x10,#0,.Lv123_prehelper_done" in asm
assert "tbnz x17,#0,.Lv123_prehelper_done" in asm
assert "at s1e1r,x9" in asm
# Each of the ten readings is guarded and taken with the stage-1 MMU still enabled.
assert asm.index(".Lv123_prehelper_done:") < asm.index("bl pi5_custom_emulate_read_v118")
assert asm.index("str w12,[x11,#3016]") < asm.index("msr sctlr_el1,x10")
assert asm.index(".Lv123_prehelper_done:") < asm.index("dc cvac,x3")
assert len(re.findall(r"str w12,\[x11,#30(?:08|12|16|20|24|28|32|36|40|44)\]",asm)) == 10
assert "str w12,[x11,#3048]" in asm
assert "str x17,[x11,#3056]" in asm and "str x10,[x11,#3064]" in asm
assert "str x14,[x11,#3000]" in asm
assert asm.index("str w12,[x11,#3016]") < asm.index("bl pi5_custom_emulate_read_v118")
assert "be32wire(be_result+3048u)==0x51a5u" in le
assert "be64wire(be_result+3000u)==gpr_elr" in le
assert "V123 RX AT" in le and "V123 RW AT" in le
assert "V123 RX PAR" in le and "V123 RW PAR" in le
assert le.index('hex("V123 RX AT"') < le.index('fail("FAIL PI5 V123 - SEE ESR/FAR/ELR ABOVE")')
# Two original stage-1 aliases are mapped to the same backing, same AttrIdx/SH,
# with different writable-vs-executable permissions. These are SOURCE invariants;
# only actual Pi5 PAR_EL1 can verify the live page tables.
assert "l3_rw[L3_IDX(WRITER_VA)+i]=page(ptr(jit_backing)+i*PAGE_BYTES,RW_XN)" in be
assert "l3_rx[L3_IDX(EXEC_VA)+i]=page(ptr(jit_backing)+i*PAGE_BYTES,RO_EXEC)" in be
assert "#define SHARE (UINT64_C(3)<<8)" in be
assert "#define RW_XN (VALID|AF|SHARE|PXN|UXN)" in be
assert "#define RO_EXEC (VALID|AF|SHARE|AP_RO|UXN)" in be
binary=(p/"build123/frf-pi5-emu68-sysinfo-v123-fault-forensics.img").read_bytes()
payload=(p/"build123/emu68_be_payload_v61.bin").read_bytes()
assert binary.count(payload)==1 and binary.find(payload)==0x380000
assert b"FRF PI5 EMU68 V1.23" in binary
prefix="/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-"
elf=p/"dev_sdlog/buildfix/emu68_be_v123_fault_forensics.elf"
sym=subprocess.check_output([prefix+"nm",str(elf)],text=True)
assert "be_exception_recover" in sym and "pi5_custom_emulate_read_v118" in sym
print("PASS: v123 captures 5 RX and 5 RW data-side words after GPR spill, before ANY C helper or SCTLR change")
print("PASS: v123 snapshots RX/RW physical-translation registers and transmits prior to fatal exit")
print("PASS: JIT aliases share physical source and page-table cache/share attributes, actual Pi5 PAR still unverified")
print("PASS: v123 embeds current BE native EMU68 JIT payload exactly once at 0x380000")
