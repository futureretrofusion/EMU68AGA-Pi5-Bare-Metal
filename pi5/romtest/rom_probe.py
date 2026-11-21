#!/usr/bin/env python3
"""Inspect a user-provided Kickstart image without copying, changing,
packaging or embedding its contents. Do NOT ship ROM data in build ZIPs.
"""
from pathlib import Path
import argparse,hashlib,sys

def describe(blob):
    size=len(blob)
    if size not in (512*1024,1024*1024):
        raise ValueError(f"Unexpected ROM image size: {size} bytes")
    banks={"F8":blob[-512*1024:]}
    if size==1024*1024:
        banks["E0"]=blob[:512*1024]
    results={}
    for name,data in banks.items():
        ident=int.from_bytes(data[:2],"big")
        opcode=int.from_bytes(data[2:4],"big")
        entry=int.from_bytes(data[4:8],"big")
        if ident not in (0x1111,0x1114,0x1116):
            raise ValueError(f"{name} unsupported ROM header ID 0x{ident:04X}")
        if opcode!=0x4ef9:
            raise ValueError(f"{name} missing JMP absolute header")
        if not 0xf80000<=entry<=0xffffff or entry&1:
            raise ValueError(f"{name} unsupported/invalid boot target 0x{entry:08X}")
        results[name]={"rom_id":f"0x{ident:04X}","entry":f"0x{entry:08X}"}
    return results

def main():
    p=argparse.ArgumentParser()
    p.add_argument("rom",type=Path,help="existing user-owned local ROM path (read-only)")
    a=p.parse_args()
    data=a.rom.read_bytes()
    try:
        banks=describe(data)
    except ValueError as e:
        print("FAIL:",e,file=sys.stderr)
        return 1
    print("PASS: file has recognisable E0/F8 Kickstart ROM headers")
    print("ROM:",a.rom)
    print("BYTES:",len(data))
    print("SHA256:",hashlib.sha256(data).hexdigest())
    print("SPLIT:", "E0 extension [0:512K], F8 main [512K:1M]" if len(data)==1048576
          else "F8 main [0:512K]")
    for name,header in banks.items():
        print(f"{name} HEADER ROM-ID={header['rom_id']} JMP-ENTRY={header['entry']}")
    print("NOTE: does not validate ROM execution, CRC policy, or read SD card on the Pi5")
    return 0

if __name__=="__main__":
    raise SystemExit(main())
