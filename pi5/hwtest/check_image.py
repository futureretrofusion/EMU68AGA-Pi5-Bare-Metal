#!/usr/bin/env python3
"""Host-only sanity checks; cannot establish physical Pi5 boot correctness."""
import pathlib, re, subprocess, hashlib, sys
b=pathlib.Path(__file__).resolve().parent / "build"
elf=b/"frf-pi5-stage.elf"
img=b/"frf-pi5-stage.img"
proc=subprocess.run(["aarch64-linux-gnu-readelf","-sW",str(elf)],capture_output=True,text=True,check=True)
sym={}
for line in proc.stdout.splitlines():
    fields=line.split()
    if len(fields)>7 and re.fullmatch(r"[0-9a-fA-F]+",fields[1]):
        sym[fields[7]]=int(fields[1],16)
for item in ("__image_start","__image_end","__text_start","__text_end",
             "__rodata_end","__stack_bottom","pi5_hw_vectors","_start"):
    if item not in sym: sys.exit("FAIL: missing "+item)
assert sym["__image_start"]==0x80000 and sym["_start"]==0x80000
assert sym["__image_end"]<0x200000
assert sym["pi5_hw_vectors"]%2048==0
assert all(sym[x]%4096==0 for x in ("__text_end","__rodata_end","__image_end"))
assert img.read_bytes()[:4]!=b"\x7fELF" and img.stat().st_size>4096
cfg=(pathlib.Path(__file__).resolve().parent/"config.txt.example").read_text()
assert "kernel_address=0x80000" in cfg and "kernel=frf-pi5-stage.img" in cfg
print("PASS: Pi5 separate image entry 0x80000, EL1 vectors, layout and config")
print("IMAGE:",img)
print("BYTES:",img.stat().st_size)
print("SHA256:",hashlib.sha256(img.read_bytes()).hexdigest())
print("NOTE: hardware execution is NOT verified by host checks")
