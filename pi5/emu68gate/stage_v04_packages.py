#!/usr/bin/env python3
"""Pi5 native Emu68 v0.4 local packages.
Source archive carries NO copyrighted ROM; PRIVATE hardware boot ZIP has
user-owned Kickstart ROM and MUST never be published, shared or committed.
"""
from pathlib import Path
import hashlib,zlib,zipfile,json,subprocess
root=Path(__file__).resolve().parents[2]
gate=Path(__file__).resolve().parent
build=gate/"build04"
donor=root/".donors/emu68-aga119"
rom=Path("/media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/"
         "PI4_54C5-87DF_PRE_PI5_2026-11-01/original_boot/kick31.rom")
pfx="FRF_PI5_NATIVE_EMU68_KICKSTART_v0.4"
def sha(b):return hashlib.sha256(b).hexdigest()
raw=rom.read_bytes()
assert len(raw)==1048576 and zlib.crc32(raw)==0x9c3ccd2e
assert sha(raw)=="62a2c04bd94933aff43f5b5c00279ed05643663ebccaf61fe40c176497375833"
assert raw[0:4]==bytes.fromhex("11144ef9")
assert raw[524288:524292]==bytes.fromhex("11144ef9")
assert raw[524292:524296]==bytes.fromhex("00f800d2")
img=(build/"frf-pi5-emu68-kick-v04.img").read_bytes()
cfg=(gate/"config_v04.txt.example").read_bytes()
assert img[:4]!=b"\x7fELF" and len(img)>5*1024*1024
assert b"kernel=frf-pi5-emu68-kick-v04.img" in cfg
assert b"initramfs kick31.rom 0x01000000" in cfg
assert b"cooling_fan=on" in cfg
assert img.find(raw[:4096])<0,"ROM content accidentally embedded in image"
head=subprocess.run(["git","-C",str(root),"rev-parse","--short","HEAD"],
                    capture_output=True,text=True,check=True).stdout.strip()
def make_zip(filename,files,restricted):
    manifest={
        "name":"FRF Pi5 native Emu68 AGA 1.119 Kickstart ROM gate",
        "version":"0.4","branch":"pi5-dev","base_commit":head,
        "native_emu68":True,"euae_present":False,
        "full_kickstart_boot_complete":False,
        "full_workbench_or_sysinfo_gui_boot_complete":False,
        "rom_first_guest_opcode_on_physical_pi5_tested":False,
        "rom_first_five_guest_opcodes_under_qemu_pass":True,
        "private_contains_user_owned_kickstart":restricted,
        "distribution_allowed":not restricted,
        "source_rom_sha256":sha(raw),
        "original_pi5_v03_kernel_not_modified":True,
        "files":{name:{"bytes":len(data),"sha256":sha(data)}
                 for name,data in sorted(files.items())}
    }
    files=dict(files)
    files["manifest.json"]=(json.dumps(manifest,indent=2,sort_keys=True)+"\n").encode()
    files["SHA256SUMS"]=("".join(f"{sha(data)}  {name}\n"
                                 for name,data in sorted(files.items()))).encode()
    target=build/filename
    with zipfile.ZipFile(target,"w",compression=zipfile.ZIP_DEFLATED,
                         compresslevel=7) as z:
        for name,data in sorted(files.items()):
            z.writestr(pfx+"/"+name,data)
    with zipfile.ZipFile(target) as z:
        assert z.testzip() is None
        for name,data in files.items():
            assert z.read(pfx+"/"+name)==data
    print("PASS:","PRIVATE" if restricted else "SOURCE ONLY",target)
    print("BYTES",target.stat().st_size,"SHA256",sha(target.read_bytes()))
    return target

private={
    "config.txt":cfg,
    "frf-pi5-emu68-kick-v04.img":img,
    "kick31.rom":raw,
    "README_PRIVATE_ROM_DO_NOT_PUBLISH.txt":(
        "Contains user's copyrighted Amiga Kickstart ROM.\n"
        "DO NOT UPLOAD, COMMIT, PUBLISH OR SHARE THIS ARCHIVE.\n"
        "Hardware test: Pi5 native Emu68 first ROM opcode only, NOT full boot.\n"
        "Preserve working native Emu68 v0.3 before installing.\n"
    ).encode(),
    "README_v04.md":(gate/"README_v04.md").read_bytes()
}
make_zip("PRIVATE_FRF_PI5_NATIVE_EMU68_KICKSTART_v0.4_LOCAL_ONLY.zip",private,True)

source={}
for path in gate.rglob("*"):
    if not path.is_file():continue
    if any(part.startswith("build") for part in path.relative_to(gate).parts):continue
    if path.name.endswith(".pyc") or "__pycache__" in path.parts:continue
    source[str(path.relative_to(root))]=path.read_bytes()
for rel in (
    "pi5/jit/jit_address.c","pi5/jit/jit_address.h",
    "pi5/jit/jit_sync.c","pi5/jit/jit_sync.h",
    "pi5/jit/prepare_donor.py","pi5/jit/Makefile",
    "pi5/jit/tests/full_unit_start.S",
    "pi5/jit/tests/full_unit_capture.S",
    "pi5/jit/tests/full_unit_stubs.c",
    "pi5/jit/tests/Makefile.unit",
    "pi5/hwtest/start.S","pi5/hwtest/display.h",
    "pi5/hwtest/runtime.c",
    "pi5/boot/uart.c","pi5/boot/uart.h",
    "pi5/README.md","PI5_FORK_STATUS.md"
):
    p=root/rel
    if p.is_file():source[rel]=p.read_bytes()
for parent in (donor/"src",donor/"include"):
    for p in parent.rglob("*"):
        if p.is_file() and p.suffix in {".c",".cpp",".h",".hpp",".S",".s",".inc",".asm"}:
            source[str(p.relative_to(root))]=p.read_bytes()
for extra in ("LICENSE","README.md"):
    p=donor/extra
    if p.is_file():source[str(p.relative_to(root))]=p.read_bytes()
assert all("euae" not in str(name).lower() for name in source)
assert all(raw[:128]!=item[:128] for item in source.values())
assert not any(name.endswith("kick31.rom") for name in source)
make_zip("FRF_PI5_NATIVE_EMU68_KICKSTART_v0.4_FULL_SOURCE.zip",source,False)
print("NO SD CARD WRITES. Hardware v0.4 awaits positive card identity and user re-insertion.")
