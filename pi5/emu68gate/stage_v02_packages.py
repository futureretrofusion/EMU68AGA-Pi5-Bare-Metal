#!/usr/bin/env python3
"""Emu68-only Pi5 v0.2 investigation packages. No E-UAE, ROM, ADF or card writes."""
from pathlib import Path
import hashlib,zipfile,json,subprocess
root=Path(__file__).resolve().parents[2]
gate=Path(__file__).resolve().parent
build=gate/"build02"
pfx="FRF_PI5_EMU68_BE_GATE_V02"
commit=subprocess.run(["git","-C",str(root),"rev-parse","--short","HEAD"],
                      capture_output=True,text=True,check=True).stdout.strip()
def sha(data):return hashlib.sha256(data).hexdigest()
def add(entries,name,path):
    if not path.is_file():raise FileNotFoundError(str(path))
    if name in entries:raise ValueError(name)
    entries[name]=path.read_bytes()
binary={}
for name,source in [
 ("frf-pi5-emu68-gate-v02.img",build/"frf-pi5-emu68-gate-v02.img"),
 ("config.txt",gate/"config_v02.txt.example"),
 ("README_v02.md",gate/"README_v02.md"),
 ("debug/emu68_be_v02.elf",build/"emu68_be_v02.elf"),
 ("debug/emu68_pi5_gate_v02.elf",build/"emu68_pi5_gate_v02.elf"),
 ("debug/emu68_be_v02.map",build/"emu68_be_v02.map"),
 ("debug/emu68_pi5_gate_v02.map",build/"emu68_pi5_gate_v02.map")
]:add(binary,name,source)
source={}
for item in [
"Makefile.v02","README_v02.md","be_payload_v02.c","le_main_v02.c",
"embed_v02.S","display_emu68_v02.c","config_v02.txt.example",
"check_gate_v02.py",
"be_start.S","be_link.ld","le_link.ld","le_be_bridge.S",
"pad_be_image.py","stage_v02_packages.py",
]:
 add(source,"pi5/emu68gate/"+item,gate/item)
for item in [
"pi5/jit/jit_address.h","pi5/jit/jit_sync.c",
"pi5/jit/jit_sync.h","pi5/jit/jit_address.c",
"pi5/jit/tests/full_unit_stubs.c",
"pi5/jit/tests/full_unit_capture.S",
"pi5/jit/Makefile","pi5/hwtest/start.S",
"pi5/hwtest/runtime.c","pi5/hwtest/display.h",
"pi5/boot/uart.c","pi5/boot/uart.h"
]:
 add(source,item,root/item)
for what,items,name in [
 ("hardware",binary,"FRF_PI5_EMU68_BE_JIT_DIAGNOSTIC_v0.2.zip"),
 ("patch-source",source,"FRF_PI5_EMU68_BE_JIT_DIAGNOSTIC_SOURCE_v0.2.zip")
]:
 manifest={"version":"0.2","type":what,
           "pi5_branch_original_commit":commit,
           "genuine_emu68_aga_119":True,
           "euae_interpreter_used":False,
           "contains_kickstart_rom":False,
           "contains_sysinfo_adf":False,
           "physical_pi5_v02_tested":False,
           "v01_original_preserved":True,
           "fixed_v01_failure":False,
           "purpose":"Differentiate BE/MMU/translation/JIT/CRC error after FAIL 6",
           "files":{k:{"sha256":sha(v),"bytes":len(v)}
                    for k,v in sorted(items.items())}}
 items=dict(items)
 items["manifest.json"]=json.dumps(manifest,indent=2,sort_keys=True).encode()
 items["SHA256SUMS"]=("".join(f"{sha(v)}  {k}\n"
                              for k,v in sorted(items.items()))).encode()
 output=build/name
 with zipfile.ZipFile(output,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=7) as z:
    for path,data in sorted(items.items()):z.writestr(pfx+"/"+path,data)
 with zipfile.ZipFile(output) as z:
    assert z.testzip() is None
    for path,data in items.items():assert z.read(pfx+"/"+path)==data
 print("PASS: local native Emu68-only v0.2",what,output)
 print("BYTES",output.stat().st_size,"SHA256",sha(output.read_bytes()))
print("No SD card writes. Original v0.1 hardware snapshot unmodified.")
