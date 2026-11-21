#!/usr/bin/env python3
"""Stage an isolated Pi5-only ZIP. NEVER opens /dev/* or any mounted media."""
from pathlib import Path
import hashlib, zipfile, subprocess, json
base=Path(__file__).resolve().parent
build=base/"build"
boot=(base/"../boot").resolve()
root=(base/"../..").resolve()
def data(path):
    return path.read_bytes()
def sha(b): return hashlib.sha256(b).hexdigest()
def serial_config():
    cfg=(boot/"config.txt.example").read_text()
    if "kernel=frf-pi5-diag.img" not in cfg: raise RuntimeError("Unexpected fallback kernel")
    if "kernel_address=" not in cfg:
        cfg+="kernel_address=0x80000\n"
    return cfg.encode()
files={
    "README.md":data(base/"README.md"),
    "config.txt":data(base/"config.txt.example"),
    "frf-pi5-stage.img":data(build/"frf-pi5-stage.img"),
    "symbols/frf-pi5-stage.elf":data(build/"frf-pi5-stage.elf"),
    "symbols/frf-pi5-stage.map":data(build/"frf-pi5-stage.map"),
    "fallback/config.txt":serial_config(),
    "fallback/frf-pi5-diag.img":data(boot/"build/frf-pi5-diag.img"),
}
assert all(len(v)>0 for v in files.values())
assert files["frf-pi5-stage.img"][:4]!=b"\x7fELF"
assert b"kernel=frf-pi5-stage.img" in files["config.txt"]
assert b"kernel_address=0x80000" in files["config.txt"]
assert b"kernel=frf-pi5-diag.img" in files["fallback/config.txt"]
try:
    commit=subprocess.run(["git","-C",str(root),"rev-parse","--short","HEAD"],
                          capture_output=True,text=True,check=True).stdout.strip()
except Exception:
    commit="unknown"
manifest={
    "package":"FRF PI5 ONLY HDMI on-screen stage debugging v0.5",
    "source_commit":commit,
    "platform":"Raspberry Pi 5 BCM2712 (not Pi3/Pi4)",
    "hardware_tested":False,
    "endianness":"AArch64 little-endian diagnostic only",
    "files":{name:{"sha256":sha(body),"bytes":len(body)} for name,body in sorted(files.items())}
}
files["manifest.json"]=(json.dumps(manifest,indent=2,sort_keys=True)+"\n").encode()
files["SHA256SUMS"]=("".join(f"{sha(v)}  {k}\n" for k,v in sorted(files.items()))).encode()
out=build/"FRF_PI5_HDMI_STAGE_DEBUG_v0.5.zip"
with zipfile.ZipFile(out,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for name,body in sorted(files.items()):
        info=zipfile.ZipInfo("FRF_PI5_STAGE_TEST_v0.5/"+name,(2026,11,1,0,0,0))
        info.compress_type=zipfile.ZIP_DEFLATED
        info.external_attr=(0o644<<16)
        z.writestr(info,body,compress_type=zipfile.ZIP_DEFLATED,compresslevel=9)
with zipfile.ZipFile(out) as z:
    assert z.testzip() is None
    for name,body in files.items():
        assert z.read("FRF_PI5_STAGE_TEST_v0.5/"+name)==body
print("PASS: isolated Pi5-only ZIP package, manifest, checksum and fallback verified")
print("PACKAGE:",out)
print("SHA256:",sha(out.read_bytes()))
print("SIZE:",out.stat().st_size)
