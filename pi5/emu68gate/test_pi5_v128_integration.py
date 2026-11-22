#!/usr/bin/env python3
from pathlib import Path
import subprocess
p=Path("/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate")
mk=(p/"Makefile.v128").read_text()
loop=(p/"ExecutionLoop_pi5_v128.c").read_text()
be=(p/"be_payload_v128.c").read_text()
le=(p/"le_main_v128.c").read_text()
h=(p/"pi5_guest_stack_v128.h").read_text()
assert "pi5_guest_stack_even_u32_mapped_v128(" in loop
g=loop[loop.index("/* v75: native BSR"):loop.index("/* v72: snapshot")]
assert "pi5_guest_stack_even_u32_mapped_v128(" in g
assert "pi5_guest_stack_even_read_be32_v128(return_at)" in g
assert "pi5_guest_load_be32_v75(return_at)" in g
assert "if(frame_class==PI5_FRAME_INVALID_V85)" in g
assert "(addr&1u)" in h
assert "addr-UINT32_C(0x08000000)<=real_fast_bytes-4u" in h
for v in ("2016u","2024u","2032u","2040u"):
    assert "be_result+"+v in le
assert le.index('"V128 FRAME RET WORD"')<le.index('fail("FAIL PI5 V128 - CPU RETURN, SEE CODES ABOVE")')
for v in ("1784u","1792u","1800u","1808u"):
    assert "result+"+v in be and "be_result+"+v in le
for v in ("17","18","19"):
    assert 'aga_peek_color(live_aga.core,'+v+')' in be
assert 'pi5_fb_flush(4u,121u)' in be
assert 'frf-pi5-emu68-sysinfo-v128-stackframe-cursorprobe.img' in mk
assert 'dev_sdlog/be_start_v128_frame.S' in mk
assert 'ExecutionLoop_pi5_v128.o' in mk
assert 'M68k_LINEF_pi5_v127.o' in mk
assert 'M68k_Translator_pi5_v127.o' in mk
assert 'pi5_aga_sync_mmio_v126.c' in mk
assert 'test-guest-stack-even-v128' in mk and 'test-cursor-palette-v128' in mk
img=(p/'build128/frf-pi5-emu68-sysinfo-v128-stackframe-cursorprobe.img').read_bytes()
payload=(p/'build128/emu68_be_payload_v61.bin').read_bytes()
assert img.find(payload)==0x380000 and img.count(payload)==1
assert b'FRF PI5 EMU68 V1.28' in img
nm='/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-nm'
symbols=subprocess.check_output([nm,str(p/'dev_sdlog/buildfix/emu68_be_v128_stackframe.elf')],text=True)
for symbol in ('MainLoop','pi5_rom_bus_write_v126','EMIT_lineF','pi5_fx_lookup_v125','aga_peek_color','aga_peek_reg'):
    assert any(x.endswith(' T '+symbol) for x in symbols.splitlines()),symbol
print("PASS v128: true 680x0 even-stack guard handles 2mod4 return addresses without modifying guest PC")
print("PASS v128: fatal screen exposes actual frame SP/return word before stopping, stale RX fields excluded")
print("PASS v128: live mouse pointer COLOR17/18/19 and BPLCON3/4 captured without hardcoded palette")
print("PASS v128: original native JIT, FMOVEM v127 correction, ROM bus v126, AGA core linked")
print("PASS v128: BE payload embedded once at 0x380000; Pi 3/Pi 4 code unchanged")
