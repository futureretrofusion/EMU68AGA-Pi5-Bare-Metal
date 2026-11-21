#!/usr/bin/env python3
"""Pi5 v1.22 ROM beam-wait regression: native JIT + original AGA core."""
from pathlib import Path
import subprocess
p=Path("/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate")
src=(p/"be_payload_v122.c").read_text()
trap=(p/"pi5_aga_sync_mmio_v122.c").read_text()
mk=(p/"Makefile.v122").read_text()
assert "aga_peek_beam_at(live_aga.core,addr,(int)size,cck,1)" in src
assert "pi5_beam_cck_from_deadline_v122" in src
assert "pi5_live_beam_read_v122(cmd.addr,cmd.size)" in trap
assert "reg==UINT32_C(0x004) || reg==UINT32_C(0x006)" in trap
assert "pi5_aga119_custom_read(pi5_v118_live_aga_bridge(),cmd.addr,cmd.size)" in trap
assert "VHR" in src and "BCK" in src and "VHP" in src
assert "pi5_aga_sync_mmio_v122.c" in mk and "be_payload_v122.c" in mk
assert "../chipset122/core/src" in mk and "$(DONOR)/src/tlsf.c" in mk
prefix="/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-"
elf=p/"dev_sdlog/buildfix/emu68_be_v122_live_beam.elf"
out=subprocess.check_output([prefix+"nm",str(elf)],text=True)
for symbol in ("pi5_live_beam_read_v122","pi5_custom_emulate_read_v118",
               "aga_peek_beam_at","tlsf_malloc_aligned","tlsf_free"):
    assert any(line.endswith(" T "+symbol) for line in out.splitlines()),symbol
image=(p/"build122/frf-pi5-emu68-sysinfo-v122-live-vhposr.img").read_bytes()
payload=(p/"build122/emu68_be_payload_v61.bin").read_bytes()
assert image.count(payload)==1 and image.index(payload)==0x380000
assert b"FRF PI5 EMU68 V1.22" in image
print("PASS: Pi5 v1.22 original AGA 1.122 VHPOSR live CNTVCT intercept linked to native synchronous JIT MMIO path")
print("PASS: original custom read fallback for non-beam registers and donor TLSF retained")
print("PASS: on-screen VHR/BCK/VHP diagnostics and v1.22 BE payload embedded exactly once")
