#!/usr/bin/env python3
"""Pi5 native Emu68/PiStormAGA 1.119 v0.6 packages.
One explicit PRIVATE ROM+ADF boot ZIP and one source-only ZIP.
Never write to removable SD or share user media over network.
"""
from pathlib import Path
import hashlib,json,zipfile,subprocess,struct,zlib
R=Path(__file__).resolve().parents[2]
G=Path(__file__).resolve().parent
B=G/"build06"
rootname="FRF_PI5_EMU68_AGA119_SYSINFO_v0.6"
def sha(b):return hashlib.sha256(b).hexdigest()
# Reuse the VERIFIABLY IDENTICAL private original ROM+ADF media from v0.5.
# Do not copy it into the public source tree or Git index.
media=(G/"build05/PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin").read_bytes()
rom=media[4096:4096+1048576]
adf=media[4096+1048576:]
assert media[:8]==b"FRF5AGA1" and len(media)==1953792
assert struct.unpack_from("<7I",media,8)==(1,4096,1048576,0x9c3ccd2e,
                                           1052672,901120,0x0df619e4)
assert zlib.crc32(rom)==0x9c3ccd2e
assert zlib.crc32(adf)==0x0df619e4
assert sha(rom)=="62a2c04bd94933aff43f5b5c00279ed05643663ebccaf61fe40c176497375833"
assert sha(adf)=="77e64513b230b2dceb8012fc747ac6b0fba2c0297b662dfac30ee1e11599830c"
kernel=(B/"frf-pi5-emu68-sysinfo-v06.img").read_bytes()
config=(G/"config_v06.txt.example").read_bytes()
readme=(G/"README_v06.md").read_bytes()
assert len(kernel)>6*1024*1024 and kernel[:4]!=b"\x7fELF"
assert b"kernel=frf-pi5-emu68-sysinfo-v06.img" in config
assert b"initramfs PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin 0x01000000" in config
assert (G/"build05/emu68_be_payload_v05.bin").read_bytes()==(B/"emu68_be_payload_v06.bin").read_bytes()
assert rom[:4096] not in kernel
assert adf[:4096] not in kernel
commit=subprocess.run(["git","-C",str(R),"rev-parse","--short","HEAD"],
                       check=True,capture_output=True,text=True).stdout.strip()
def stage(output,files,private):
    assert files and all(isinstance(v,bytes) and v for v in files.values())
    for path in files:
        if not private:
            assert not path.endswith(".adf") and not path.endswith(".rom")
            assert "PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin" not in path
    metadata={
      "project":"Native Emu68 1.119 + PiStormAGA 1.119 on isolated Pi5 fork",
      "version":"0.6","head_at_build":commit,
      "native_emu68_jit":True,
      "aga_original_119_core":True,
      "sysinfo_adf_virtual_df0":True,
      "mouse_hid_report_to_amiga_registers":True,
      "pi5_rp1_usb_xhci_host_active":False,
       "hardware_real_aga_boot_tested":False,
      "physical_v05_return_hex":"0x15",
      "physical_v05_guard_failure_decimal":21,
      "physical_v06_tested":False,
      "v06_be_payload_byte_identical_to_v05":True,
      "fix":"LE bridge AArch64 AAPCS x1=rom_pa w2=rom_bytes",
      "kickstart_full_boot_complete":False,
      "sysinfo_gui_reached":False,
      "private_user_rom_and_adf":private,
      "distribution_allowed":not private,
      "pi3_pi4_source_changed":False,
      "files":{k:{"sha256":sha(v),"size":len(v)}for k,v in sorted(files.items())}}
    entries=dict(files)
    entries["manifest.json"]=(json.dumps(metadata,indent=2,sort_keys=True)+"\n").encode()
    entries["SHA256SUMS"]=("".join(f"{sha(v)}  {k}\n" for k,v in sorted(entries.items()))).encode()
    path=B/output
    with zipfile.ZipFile(path,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=7) as z:
        for name,blob in sorted(entries.items()):z.writestr(rootname+"/"+name,blob)
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None
        for name,blob in entries.items():assert z.read(rootname+"/"+name)==blob
    print("PASS:",("PRIVATE" if private else "SOURCE"),path)
    print("SIZE",path.stat().st_size,"SHA256",sha(path.read_bytes()))

private={
 "config.txt":config,
 "frf-pi5-emu68-sysinfo-v06.img":kernel,
 "PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin":media,
 "README_v06.md":readme,
 "DO_NOT_PUBLISH_PRIVATE_MEDIA.txt":(
     "PRIVATE user Kickstart ROM and SysInfo ADF are embedded in this ZIP.\n"
     "NEVER upload to GitHub, public file servers or distribute.\n"
     "Hardware integration test only; NOT yet a full Amiga/GUI boot.\n"
     "Physical RP1 USB mouse host is NOT yet working.\n").encode()
}
stage("PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_v0.6_LOCAL_ONLY.zip",private,True)

sources={}
included=[G,R/"pi5/chipset119",R/"core",R/"pi5/jit",R/"pi5/hwtest",R/"pi5/boot"]
for base in included:
 for p in base.rglob("*"):
    if not p.is_file() or p.is_symlink():continue
    parts=p.relative_to(base).parts
    if any(n.startswith("build") or n in ("__pycache__",".git") for n in parts):continue
    if p.suffix not in (".c",".cpp",".h",".hpp",".S",".s",".ld",".py",".md",".txt",".dts",".sh",".inc") and p.name not in (".gitignore","Makefile","Makefile.v05","Makefile.kickstart-five","Makefile.kickstart-qemu"):continue
    sources[str(p.relative_to(R))]=p.read_bytes()
for base in (R/".donors/emu68-aga119/src",R/".donors/emu68-aga119/include"):
 for p in base.rglob("*"):
    if p.is_file() and not p.is_symlink() and p.suffix in (".c",".cpp",".h",".hpp",".S",".s",".inc",".asm"):
        sources[str(p.relative_to(R))]=p.read_bytes()
for name in ("PI5_FORK_STATUS.md","pi5/README.md"):
    sources[name]=(R/name).read_bytes()
assert not any("euae" in k.lower() for k in sources)
assert not any(v.startswith(b"FRF5AGA1") for v in sources.values())
assert not any(len(v)==901120 or len(v)==1048576 for v in sources.values())
stage("FRF_PI5_EMU68_AGA119_SYSINFO_v0.6_FULL_SOURCE.zip",sources,False)
print("PASS: no removable card writes and private user media absent from source ZIP")
