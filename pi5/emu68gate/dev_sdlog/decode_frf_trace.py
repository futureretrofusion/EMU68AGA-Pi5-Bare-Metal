#!/usr/bin/env python3
"""Decode the CRC-verified FRFTRACE.BIN journal without changing it.
Run on a copy of FRFTRACE.BIN extracted from SD or fake image.
Example:
  mcopy -i /dev/sdf1 ::FRFTRACE.BIN /tmp/FRFTRACE.BIN
  python3 decode_frf_trace.py /tmp/FRFTRACE.BIN --tail 100
"""
import argparse
from pathlib import Path
import struct
import zlib

p=argparse.ArgumentParser()
p.add_argument("file",type=Path)
p.add_argument("--tail",type=int,default=100)
args=p.parse_args()
data=args.file.read_bytes()
if len(data)!=2048*512:
    raise SystemExit(f"Unexpected FRFTRACE.BIN size: {len(data)}; expected 1048576 bytes")
if not data.startswith(b"FRF EMU68 SD LOG V1"):
    raise SystemExit("Invalid FRFTRACE.BIN allocation signature")
items=[]
bad=[]
for slot in range(1,2048):
    b=data[slot*512:(slot+1)*512]
    if not any(b):
        continue
    if b[:8]!=b"FRFLOG1 ":
        bad.append((slot,"record marker"))
        continue
    seq=struct.unpack_from("<I",b,480)[0]
    crc=struct.unpack_from("<I",b,508)[0]
    if not seq or seq==0xFFFFFFFF or crc!=zlib.crc32(b[:508]):
        bad.append((slot,"checksum/sequence"))
        continue
    txt=b.split(b"\r\n",1)[0].split(b"\x00",1)[0].decode("ascii","replace")
    items.append((seq,slot,txt))
items.sort()
print(f"FRFTRACE records: {len(items)} valid, {len(bad)} invalid, slots 1..2047")
if items:
    print(f"Sequence range: {items[0][0]}..{items[-1][0]}")
for seq,slot,text in items[-max(args.tail,0):]:
    print(f"slot {slot:04d}: {text}")
if bad:
    print("Invalid slots:",", ".join(f"{s} ({cause})" for s,cause in bad[:20]))
