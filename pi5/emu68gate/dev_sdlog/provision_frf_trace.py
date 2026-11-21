#!/usr/bin/env python3
"""Safe one-time FRFTRACE.BIN FAT32 preallocation (no runtime FAT writes).
Do not run on user cards until the exact Pi5 SD identity is reverified.
Usage:
  python3 provision_frf_trace.py /path/to/FAT32.img --expected-serial CFA01234
Actual Pi5 boot FAT: --expected-serial FEE67C20 (verify MBR start 63
and active Pi5 kernel separately before ever touching a physical card).
"""
from pathlib import Path
import argparse,struct,subprocess,tempfile,os

def u32(b,n):return struct.unpack_from("<I",b,n)[0]
def u16(b,n):return struct.unpack_from("<H",b,n)[0]
p=argparse.ArgumentParser()
p.add_argument("volume",type=Path)
p.add_argument("--expected-serial",required=True)
p.add_argument("--confirm-device-write",action="store_true")
a=p.parse_args()
if a.volume.is_block_device() and not a.confirm_device_write:
    raise SystemExit("Safety stop: physical device writes require explicit --confirm-device-write")
with a.volume.open("rb") as f:v=f.read(512)
serial=int(a.expected_serial,16)
if v[510:512]!=b'\x55\xaa' or u16(v,11)!=512 or u32(v,67)!=serial:
    raise SystemExit("Safety stop: FAT32 signature or expected volume serial doesn't match")
if a.volume.is_block_device():
    device=str(a.volume)
    mounted=subprocess.run(["findmnt","-rn","-S",device],capture_output=True,text=True)
    if mounted.stdout.strip():
        raise SystemExit("Safety stop: FAT32 volume is mounted")
    # Additional exact-card layout/active-build checks must be performed
    # by guarded SD installer before invoking this file-creation tool.
    raise SystemExit("Safety stop: physical card provisioning disabled until validated by guarded installer")
directory=subprocess.run(["mdir","-i",str(a.volume),"::FRFTRACE.BIN"],
    text=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
if directory.returncode==0:
    raise SystemExit("FRFTRACE.BIN already exists. Refusing to overwrite existing forensic records.")
with tempfile.TemporaryDirectory() as tmp:
    log=Path(tmp)/"FRFTRACE.BIN"
    with log.open("wb") as f:
        magic=b"FRF EMU68 SD LOG V1"
        f.write(magic + bytes(512-len(magic)))
        f.truncate(2048*512)
    subprocess.run(["mcopy","-i",str(a.volume),str(log),"::FRFTRACE.BIN"],check=True)
    check=Path(tmp)/"verify.bin"
    subprocess.run(["mcopy","-i",str(a.volume),"::FRFTRACE.BIN",str(check)],check=True)
    if check.read_bytes()!=log.read_bytes():
        raise SystemExit("Failed FAT32 preallocated file readback comparison.")
print("PASS: one-time 1MiB FRFTRACE.BIN preallocation and byte-for-byte FAT32 readback.")
print("Note: native logger must still validate the FAT32 cluster chain and physical SDHCI before writing.")
