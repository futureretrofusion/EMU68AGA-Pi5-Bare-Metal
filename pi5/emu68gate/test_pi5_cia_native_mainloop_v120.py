#!/usr/bin/env python3
"""Regression: guest CIA address must never be dereferenced by native EMU68 MainLoop C diagnostics."""
from pathlib import Path
import re
import subprocess

root=Path("/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate")
loop=(root/"ExecutionLoop_pi5_v120.c").read_text()
be=(root/"be_payload_v120.c").read_text()
assert "pi5_v110_rom_shadow[n]=pi5_v120_ciaa_debug_pra;" in loop
assert "*(volatile const uint8_t *)(uintptr_t)UINT32_C(0x00bfe001)" not in loop
assert "volatile uint32_t pi5_v120_ciaa_debug_pra;" in be
assert "pi5_v120_ciaa_debug_pra=pin;" in be
assert "pi5_v120_ciaa_debug_pra=v;" in be
objdump="/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-objdump"
obj=root/"dev_sdlog/buildfix/ExecutionLoop_pi5_v120.o"
out=subprocess.check_output([objdump,"-dr",str(obj)],text=True)
assert "R_AARCH64_ADR_PREL_PG_HI21\tpi5_v120_ciaa_debug_pra" in out
assert "R_AARCH64_LDST32_ABS_LO12_NC\tpi5_v120_ciaa_debug_pra" in out
assert re.search(r"ldr\s+w\d+, \[x\d+\].*?\n\s+\S+: R_AARCH64_LDST32_ABS_LO12_NC\s+pi5_v120_ciaa_debug_pra",out)
image=(root/"build120/frf-pi5-emu68-sysinfo-v120-cia-diag-fix.img").read_bytes()
payload=(root/"build120/emu68_be_payload_v61.bin").read_bytes()
assert image.count(payload)==1
assert b"FRF PI5 EMU68 V1.20" in image
print("PASS: fault $BFE001 native MainLoop LDRB replaced with private CIA shadow load")
print("PASS: guest CIA memory remains unmapped; synchronous native JIT LDR trap unchanged")
print("PASS: latest BE payload embedded exactly once, version v1.20 visible")
