#!/usr/bin/env python3
"""PRIVATE native Emu68+PiStormAGA Pi5 firmware bundle.
No Emu68/E-UAE CPU code involved in this media packer.
Header versioned and CRC-protected, 4KiB aligned ROM, immutable ADF.
"""
from pathlib import Path
import struct,hashlib,zlib
ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/"pi5/emu68gate/build05"
ROM=Path("/media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/"
 "PI4_54C5-87DF_PRE_PI5_2026-11-01/original_boot/kick31.rom")
ADF=Path("/home/fff2025/Downloads/SysInfo.adf")
MAGIC=b"FRF5AGA1"
HEAD=4096
ROM_LEN=1048576
ADF_LEN=901120
EXPECTED_ROM_SHA="62a2c04bd94933aff43f5b5c00279ed05643663ebccaf61fe40c176497375833"
EXPECTED_ADF_SHA="77e64513b230b2dceb8012fc747ac6b0fba2c0297b662dfac30ee1e11599830c"
def sha(b):return hashlib.sha256(b).hexdigest()
def pack():
    a=ROM.read_bytes();b=ADF.read_bytes()
    assert len(a)==ROM_LEN and sha(a)==EXPECTED_ROM_SHA
    assert len(b)==ADF_LEN and sha(b)==EXPECTED_ADF_SHA
    assert zlib.crc32(a)==0x9c3ccd2e and zlib.crc32(b)==0x0df619e4
    assert a[524288:524296]==bytes.fromhex("11144ef900f800d2")
    assert b[:4]==b"DOS\x00"
    assert int.from_bytes(b[880*512:880*512+4],"big")==2
    # 8-byte magic followed by LE 32-bit version/offset/len/checksum fields
    h=MAGIC+struct.pack("<7I",1,HEAD,ROM_LEN,zlib.crc32(a),
                       HEAD+ROM_LEN,ADF_LEN,zlib.crc32(b))
    h+=bytes(HEAD-len(h))
    blob=h+a+b
    assert len(blob)==HEAD+ROM_LEN+ADF_LEN
    OUT.mkdir(exist_ok=True)
    dest=OUT/"PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin"
    dest.write_bytes(blob)
    assert dest.read_bytes()==blob
    print("PASS: genuine user ROM E0/F8 and SysInfo DD ADF packed")
    print("PRIVATE DO NOT PUBLISH:",dest)
    print("BYTES:",len(blob))
    print("ROM_CRC32:",hex(zlib.crc32(a)),"ADF_CRC32:",hex(zlib.crc32(b)))
    print("BUNDLE_SHA256:",sha(blob))
if __name__=="__main__":pack()
