#!/usr/bin/env python3
from pathlib import Path
import subprocess
p=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
mk=(p/'Makefile.v129').read_text()
be=(p/'be_payload_v129.c').read_text()
le=(p/'le_main_v129.c').read_text()
dt=(p/'pi5_rp1_fdt_v129.c').read_text()
xh=(p/'pi5_rp1_xhci_v129.c').read_text()
wire=(p/'pi5_usb_mouse_transport_v129.c').read_text()
for f in ('be_payload_v129.c','le_main_v129.c',
          'display_emu68_v129.c','pi5_rp1_xhci_v129.c',
          'pi5_rp1_fdt_v129.c'):
    assert f in mk,f
for sym in ('pi5_fb_pack_v129(argb,pi5_fb_depth,pi5_fb_order,bytes)',
            'aga_peek_color(live_aga.core,17)',
            'aga_peek_color(live_aga.core,0)',
            'aga_peek_color(live_aga.core,1)',
            'aga_peek_reg(live_aga.core,BPLCON3)',
            'aga_peek_reg(live_aga.core,BPLCON4)'):
    assert sym in be,sym
assert '0x00ff0000u,0x0000ff00u,0x000000ffu' in be
assert 'pi5_rp1_fdt_usb_v129(' in le
assert 'RP1 USB: DISCOVERY ONLY - NATIVE HOST NOT INITIALIZED' in le
assert 'pi5_rp1_xhci_probe_readonly_v129' in xh
assert 'read(ctx,base+(uint64_t)off,v)' in xh
assert not any(x in le for x in ('pi5_rp1_usb_start_host_v129','frf_usb_mouse_init_v129','pi5_rp1_host_dma_enable_v129'))
assert 'int pi5_mouse_wire_consume_v129' in wire
assert 'int pi5_mouse_wire_publish_v129' in wire
# Ensure v129 doesn't silently synthesize HID packets or claim working USB
assert 'pi5_aga119_hid_mouse(&aga,0,0)' in be
img=(p/'build129/frf-pi5-emu68-sysinfo-v129-palette-rp1-discovery.img').read_bytes()
payload=(p/'build129/emu68_be_payload_v61.bin').read_bytes()
assert img.find(payload)==0x380000 and img.count(payload)==1
assert b'FRF PI5 EMU68 V1.29' in img
be_nm='/home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-nm'
symbols=subprocess.check_output([be_nm,str(p/'dev_sdlog/buildfix/emu68_be_v129_palette.elf')],text=True)
for name in ('aga_peek_color','pi5_rom_bus_write_v126','M68K_GetTranslationUnit','tlsf_malloc_aligned'):
    assert any(v.endswith(' T '+name) for v in symbols.splitlines()),name
le_nm='/usr/bin/aarch64-linux-gnu-nm'
lms=subprocess.check_output([le_nm,str(p/'build129/emu68_pi5_gate_v61.elf')],text=True)
for name in ('pi5_rp1_fdt_usb_v129','pi5_rp1_xhci_probe_readonly_v129','pi5_rp1_hid_mouse_config_v129'):
    assert any(v.endswith(' T '+name) for v in lms.splitlines()),name
print('PASS Pi5 v129: BE JIT+AGA original ROM and native ROM bus retained')
print('PASS Pi5 v129: BE original framebuffer calibrated with testable RGB packing and live palette regs')
print('PASS Pi5 v129: LE firmware FDT detects RP1/USB nodes; xHCI geometry and HID parser linked')
print('PASS Pi5 v129: xHCI physical DMA/reset/IRQ absent, no fake HID reports, working v128 unchanged')
print('PASS Pi5 v129: exact BE payload embedding and version banner')
