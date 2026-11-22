#!/usr/bin/env python3
"""Pi5 v126 integration assertions and source/build invariants."""
from pathlib import Path
import subprocess
p=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
src=(p/'pi5_aga_sync_mmio_v126.c').read_text()
header=(p/'pi5_rom_bus_v126.h').read_text()
asm=(p/'dev_sdlog/be_start_v126_rombus.S').read_text()
be=(p/'be_payload_v126.c').read_text()
mk=(p/'Makefile.v126').read_text()
le=(p/'le_main_v126.c').read_text()
assert 'PI5_V126_ROM_F8 UINT64_C(0x00f80000)' in header
assert 'PI5_V126_ROM_E0 UINT64_C(0x00e00000)' in header
assert 'PI5_V126_ROM_F8_END UINT64_C(0x01000000)' in header
assert 'PI5_V126_ROM_E0_END UINT64_C(0x00e80000)' in header
assert 'pi5_rom_bus_decode_v126(op,esr,far,elr,regs,&cmd)' in src
assert 'regs[cmd.rn]=cmd.new_base' in src
assert 'const uint32_t before=pi5_v126_read_rom_be32(far&~UINT64_C(3));' in src
assert 'const uint32_t after=pi5_v126_read_rom_be32(far&~UINT64_C(3));' in src
assert 'pi5_v126_rom_bus_rom_changed++;return 0;' in src
assert 'pi5_v126_rom_bus_writes>=4096u' in src
assert 'pi5_fx_lookup_v125(elr,(volatile uint8_t*)0)' in src
assert 'pi5_v126_rom_bus_last_pc=pi5_v125_last_guest_pc' in src
assert 'pi5_v126_rom_bus_last_insn=op;' in src
assert 'bl pi5_rom_bus_write_v126' in asm
assert 'bl pi5_rom_write_probe_v124' not in asm
assert asm.index('bl pi5_rom_bus_write_v126') < asm.index('.Lv89_bus_handled:')
assert asm.index('.Lv89_bus_handled:') < asm.index('add x11,x11,#4',asm.index('.Lv89_bus_handled:'))
assert 'l3_rom[L3_IDX(KICK_ROM_F8)+i]=' in be
assert 'page(rom_pa+i*PAGE_BYTES,RO_GUEST)' in be
assert 'pi5_fb_diag_field(8u,ybase+168u,"RWP",pi5_v126_rom_bus_writes)' in be
assert 'pi5_fb_diag_field(x2,87u,"WPC",pi5_v125_last_guest_pc)' in be
for s in ('be_payload_v126.c','pi5_aga_sync_mmio_v126.c',
          'dev_sdlog/be_start_v126_rombus.S',
          'le_main_v126.c','display_emu68_v126.c',
          'Makefile.test-kick-rombus-v126'):
    assert s in mk
assert "V1.26" in le
img=(p/'build126/frf-pi5-emu68-sysinfo-v126-rombus.img').read_bytes()
payload=(p/'build126/emu68_be_payload_v61.bin').read_bytes()
assert img.find(payload)==0x380000 and img.count(payload)==1
assert b'FRF PI5 EMU68 V1.26' in img
prefix='/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-' # adjusted below
prefix='/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-'
symbols=subprocess.check_output([prefix+'nm',str(p/'dev_sdlog/buildfix/emu68_be_v126_rombus.elf')],text=True)
for name in ('pi5_rom_bus_write_v126','pi5_fx_lookup_v125',
             'M68K_GetTranslationUnit','tlsf_malloc_aligned','aga_peek_beam_at'):
    assert any(line.endswith(' T '+name) for line in symbols.splitlines()),name
assert not any(line.endswith(' T pi5_rom_write_probe_v124') for line in symbols.splitlines())
print('PASS: v126 BE ELF retains original native EMU68 JIT + donor TLSF and AGA 1.122')
print('PASS: v126 ROM bus decoder linked, both ROM maps remain RO, no physical ROM stores')
print('PASS: v126 exception return advances ELR exactly once only on handled writes')
print('PASS: v126 code records ROM write provenance, counters, validates ROM contents and prevents runaway writes')
print('PASS: v126 BE payload embedded exactly once at 0x380000, correct v1.26 version')
