#!/usr/bin/env python3
"""Offline acceptance gate for fixed BE + FAT32 logger prototype.
No physical SD operations. No exposure of proprietary Kickstart/ADF payload.
"""
from pathlib import Path
import hashlib,subprocess,re
r=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
d=r/'dev_sdlog'
o=d/'buildfix'
be=o/'emu68_be_payload_fixed.bin'
le=o/'emu68_fp_sdlog_dev.elf'
assert be.exists() and le.exists()
payload=be.read_bytes()
whole=le.read_bytes()
sha=hashlib.sha256(payload).hexdigest()
header=(o/'be_fingerprint_fixed_dev.h').read_text()
assert f'0x{sha[:16]}' in header and sha in header
assert whole.find(payload)>=0, 'LE ELF must embed exact BE byte-for-byte payload'
beelf=o/'emu68_be_fixed.elf'
cmd=['aarch64-linux-gnu-objdump','-d',str(beelf)]
dis=subprocess.check_output(cmd,text=True,timeout=20)
assert '<MainLoop>:' in dis
body=dis.split('<MainLoop>:',1)[1].split('\n\n',1)[0]
bad=[
    r'\bstp\s+x29,\s*x30\b',
    r'\bldp\s+x29,\s*x30\b',
    r'\bmov\s+x29,\s*sp\b',
    r'\badd\s+x29,\s*sp\b',
]
for pattern in bad:
    assert not re.search(pattern,body),f'Compiler reintroduced x29 host frame pointer: {pattern}'
# The context ABI requires guest w29.
assert '<M68K_SaveContext>:' in dis and '<M68K_LoadContext>:' in dis
assert 'stp\tw28, w29' in dis and 'ldp\tw28, w29' in dis
# Full two-endian build and expected entry mapping.
for elf, endian in ((beelf,'big endian'),(le,'little endian')):
    info=subprocess.check_output(['aarch64-linux-gnu-readelf','-h',str(elf)],text=True)
    assert endian in info
# Validate link symbols and that writer is ONLY in dev ELF, not existing boot.
sym=subprocess.check_output(['aarch64-linux-gnu-nm',str(le)],text=True)
for x in ('frf_fatlog_open','frf_fatlog_record','pi5_sdlog_init',
          'pi5_sdlog_prepare_detail','pi5_sdlog_record_pending'):
    assert re.search(rf'\s[Tt]\s+{x}$',sym,re.M),x
# source audit: never enable logger without file sector bounds.
sd=(d/'pi5_sdlog_native_candidate.c').read_text()
assert 'FRF_LOG_SECTORS' in sd
assert 'lba<=journal.file_start' in sd
assert 'DEV_BOOT_LBA UINT32_C(63)' in sd
assert 'DEV_FAT_SERIAL UINT32_C(0xFEE67C20)' in sd
fat=(d/'frf_fatlog.c').read_text()
assert 'Mirrored FATs must agree' in fat
assert 'FRF_LOG_FRAGMENTED' in fat
print('PASS: BE/LE cross-endian linked, exact corrected BE payload embedded')
print('PASS: native MainLoop cannot restore guest x29 as a host frame pointer')
print('PASS: all required SD journal symbols and strict physical sector bounds present')
print('FIXED_BE_SHA256',sha)
print('DEV_ELF_SHA256',hashlib.sha256(whole).hexdigest())
print('SD_HW_STATUS UNVERIFIED: no Raspberry Pi 5 controller access in host tests')
