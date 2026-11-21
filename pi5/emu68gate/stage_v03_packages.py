#!/usr/bin/env python3
"""Local-only native Emu68 Pi5 v0.3 cache fix hardware gate packager.
Genuine MPL2 Emu68 donor and Pi5 gate source; NO Kickstart / ADF / E-UAE.
Never touches raw or mounted boot media.
"""
from pathlib import Path
import hashlib,json,zipfile,subprocess

ROOT=Path(__file__).resolve().parents[2]
GATE=Path(__file__).resolve().parent
OUTPUT=GATE/"build03"
DONOR=ROOT/".donors/emu68-aga119"
PREFIX="FRF_PI5_EMU68_NATIVE_BE_JIT_v0.3"
def digest(b):return hashlib.sha256(b).hexdigest()
def file(p):
    if not p.is_file():raise FileNotFoundError(str(p))
    return p.read_bytes()
def add_files(files,paths):
    for p in paths:
        p=Path(p)
        if p.is_file():
            rel=str(p.relative_to(ROOT))
            if rel in files:raise RuntimeError("duplicate "+rel)
            files[rel]=file(p)

gate_paths=[p for p in GATE.rglob("*") if p.is_file()
            and not any(t.startswith("build") for t in p.relative_to(GATE).parts)
            and "__pycache__" not in p.parts and p.suffix!=".pyc"]
source={}
add_files(source,gate_paths)
add_files(source,[ROOT/"PI5_FORK_STATUS.md",ROOT/"pi5/README.md"])
add_files(source,[ROOT/"pi5/jit/Makefile",
    ROOT/"pi5/jit/jit_address.c",ROOT/"pi5/jit/jit_address.h",
    ROOT/"pi5/jit/jit_sync.c",ROOT/"pi5/jit/jit_sync.h",
    ROOT/"pi5/jit/check_abi.py",ROOT/"pi5/jit/prepare_donor.py",
    ROOT/"pi5/jit/README.md",
    ROOT/"pi5/jit/tests/full_unit_stubs.c",
    ROOT/"pi5/jit/tests/full_unit_capture.S",
    ROOT/"pi5/jit/tests/full_unit_start.S",
    ROOT/"pi5/jit/tests/full_unit_main.c",
    ROOT/"pi5/jit/tests/Makefile.unit",
    ROOT/"pi5/hwtest/start.S",ROOT/"pi5/hwtest/runtime.c",
    ROOT/"pi5/hwtest/display.h",
    ROOT/"pi5/hwtest/mmu.h",
    ROOT/"pi5/boot/uart.c",ROOT/"pi5/boot/uart.h"])
# All Emu68 donor source files relevant to the standalone 1.119 translator,
# without git history or boot firmware binaries or private user media.
types={".c",".cpp",".h",".hpp",".S",".s",".inc",".asm"}
donor_files=[p for root in (DONOR/"src",DONOR/"include")
             for p in root.rglob("*") if p.is_file() and p.suffix in types]
add_files(source,donor_files)
add_files(source,[DONOR/"LICENSE",DONOR/"README_v03.md",DONOR/"CODING_STYLE.md"])
image=OUTPUT/"frf-pi5-emu68-gate-v03.img"
be=OUTPUT/"emu68_be_v03.elf"
le=OUTPUT/"emu68_pi5_gate_v03.elf"
configs=GATE/"config_v03.txt.example"
assert image.stat().st_size>1000000 and be.stat().st_size>1000000
assert "kernel=frf-pi5-emu68-gate.img" in configs.read_text()
assert any(p.endswith("M68k_Translator.c") for p in source), "Missing donor"
assert any(p.endswith("M68k.h") for p in source), "Missing donor header"
assert not any("euae" in p.lower() or "cpuemu_6" in p.lower()
               for p in source), "E-UAE accidentally bundled"
# Lightweight hardware package separate from full source code archive.
binary={
"frf-pi5-emu68-gate-v03.img":file(image),
"config.txt":file(configs),
"README.txt":file(GATE/"README_v03.md"),
"debug/emu68_pi5_gate.elf":file(le),
"debug/emu68_be.elf":file(be),
"debug/emu68_be.map":file(OUTPUT/"emu68_be_v03.map"),
"debug/emu68_pi5_gate.map":file(OUTPUT/"emu68_pi5_gate_v03.map")}
version=subprocess.run(["git","-C",str(ROOT),"rev-parse","--short","HEAD"],
                       text=True,capture_output=True,check=True).stdout.strip()
for what,entries,filename in (
    ("hardware candidate",binary,"FRF_PI5_NATIVE_EMU68_BE_JIT_GATE_v0.3.zip"),
    ("full-source",source,"FRF_PI5_NATIVE_EMU68_BE_JIT_FULL_SOURCE_v0.3.zip")):
    assert all(entries.values())
    manifest={
      "project":"FRF bare-metal Pi5 / genuine Emu68 AGA 1.119",
      "type":what,"version":"0.3",
      "pi5_branch_commit_at_packaging":version,
      "pi3_pi4_modified":False,"euae_present":False,
      "contains_kickstart_rom":False,"contains_sysinfo_adf":False,
      "pi5_physical_hardware_test_passed":False,
      "kickstart_adf_boot_passed":False,
      "notes":"v0.3 fixes BE result cache visibility on MMU-off return; physical test pending",
      "files":{k:{"sha256":digest(v),"size":len(v)}
               for k,v in sorted(entries.items())}}
    entries=dict(entries)
    entries["manifest.json"]=(json.dumps(manifest,indent=2,sort_keys=True)+"\n").encode()
    entries["SHA256SUMS"]=("".join(f"{digest(v)}  {k}\n" for k,v in
                                 sorted(entries.items()))).encode()
    out=OUTPUT/filename
    with zipfile.ZipFile(out,"w",compression=zipfile.ZIP_DEFLATED,
                         compresslevel=7) as z:
        for path,data in sorted(entries.items()):
            z.writestr(PREFIX+"/"+path,data)
    with zipfile.ZipFile(out) as z:
        assert z.testzip() is None
        for path,data in entries.items():
            assert z.read(PREFIX+"/"+path)==data
    print("PASS: LOCAL",what,"Emu68-only ZIP",out)
    print("BYTES:",out.stat().st_size)
    print("SHA256:",digest(out.read_bytes()))
print("NO ROM/ADF MEDIA, NO E-UAE, NO CARD WRITES")
