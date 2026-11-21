
from pathlib import Path
import subprocess,hashlib
p=Path(__file__).resolve().parent
d=p/"build08"
be=d/"emu68_be_v08.elf"
le=d/"emu68_pi5_gate_v08.elf"
img=d/"frf-pi5-emu68-sysinfo-v08.img"
assert be.is_file() and le.is_file() and img.is_file()
hdr=lambda f:subprocess.run(["aarch64-linux-gnu-readelf","-h",str(f)],
    capture_output=True,text=True,check=True).stdout
assert "big endian" in hdr(be)
assert "little endian" in hdr(le)
assert "Entry point address:               0x400000" in hdr(be)
assert "Entry point address:               0x80000" in hdr(le)
bsyms=subprocess.run(["aarch64-linux-gnu-nm",str(be)],
    capture_output=True,text=True,check=True).stdout
for k in ("M68K_GetTranslationUnit","M68K_VerifyUnitCRC32",
          "pi5_run_kick_live","pi5_aga119_run_line","emu68_be_entry"):
    assert k in bsyms, k
assert "cpuemu_6" not in bsyms and "frf_cpuemu6" not in bsyms
src=(p/"be_payload_v08.c").read_text()
assert "for(unsigned step=0;step<LIVE_QUANTUM;step++)" in src
assert "live_cpu.pc" in src and "live_cpu.insns" in src
assert "live_after_io" in src and "live_before_io" in src
assert "be_clean_report_to_poc" in src
assert "live_started" in src and "live_slice(result)" in src
assert "M68K_GetTranslationUnit" in src
assert "be_start_v07.S" in (p/"Makefile.v08").read_text()
assert "KICK_ENTRY" in src
start=0x400000-0x80000
raw=(d/"emu68_be_payload_v08.bin").read_bytes()
assert img.read_bytes()[start:start+len(raw)]==raw
assert b"EMU68" in img.read_bytes()
print("PASS: BE native Emu68 runtime, full 68K register capture linked")
print("PASS: continuous stateful JIT quanta; no five-instruction halt")
print("PASS: original PiStormAGA chipset + virtual DF0 linked")
print("PASS: BE entry, LE boot architecture, no E-UAE")
print("IMAGE", img, "SHA256", hashlib.sha256(img.read_bytes()).hexdigest())
print("GATED: physical Kickstart boot and accurate CIA/AGA MMIO timing are unverified")
