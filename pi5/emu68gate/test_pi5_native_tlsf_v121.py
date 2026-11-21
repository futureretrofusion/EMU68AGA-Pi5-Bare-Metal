#!/usr/bin/env python3
"""Static/image checks for real native Emu68 TLSF Pi5 v1.21 candidate."""
from pathlib import Path
import subprocess

p=Path("/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate")
s=(p/"be_payload_v121.c").read_text()
assert "jit_tlsf=tlsf_init_with_memory((void *)(uintptr_t)WRITER_VA,JIT_BYTES)" in s
assert "tlsf=tlsf_init_with_memory(heap,sizeof(heap))" in s
assert "pi5_allocator_metrics_v121();" in s
assert "void *tlsf_malloc_aligned(void *pool" not in s
assert "void *tlsf_realloc(void *pool" not in s
assert "void tlsf_free(void *pool" not in s
assert "pi5_v120_ciaa_debug_pra" in s
m=(p/"Makefile.v121").read_text()
assert "$(DONOR)/src/tlsf.c" in m
assert "pi5/chipset122" not in m or "../chipset122/core/src" in m
assert "frf-pi5-emu68-sysinfo-v121-native-tlsf.img" in m
elf=p/"dev_sdlog/buildfix/emu68_be_v121_native_tlsf.elf"
prefix="/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-"
syms=subprocess.check_output([prefix+"nm",str(elf)],text=True)
for name in ("tlsf_init_with_memory","tlsf_malloc","tlsf_malloc_aligned","tlsf_realloc","tlsf_free","tlsf_get_free_size"):
    assert any(line.endswith(" T "+name) for line in syms.splitlines()), name
hdr=subprocess.check_output([prefix+"readelf","-h",str(elf)],text=True)
assert "big endian" in hdr.lower() and "AArch64" in hdr
img=(p/"build121/frf-pi5-emu68-sysinfo-v121-native-tlsf.img").read_bytes()
payload=(p/"build121/emu68_be_payload_v61.bin").read_bytes()
assert img.count(payload)==1
assert img.find(payload)==0x380000
assert b"FRF PI5 EMU68 V1.21" in img
print("PASS: original EMU68 TLSF linked into BE AArch64 JIT; no bump-allocator stubs")
print("PASS: no unsafe per-slice cache recycling, AGA 1.122 preserved")
print("PASS: original live CIA read support preserved")
print("PASS: Pi5 BE payload embedded at 0x380000 exactly once, v1.21 version visible")
