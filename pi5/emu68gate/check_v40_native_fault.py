from pathlib import Path
import subprocess, hashlib, re
p=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
out=p/'build40';be=out/'emu68_be_v40.elf';le=out/'emu68_pi5_gate_v40.elf';img=out/'frf-pi5-emu68-sysinfo-v40.img'
assert all(f.is_file() for f in (be,le,img))
def syms(f):
 result={}
 for line in subprocess.check_output(['aarch64-linux-gnu-nm','-n',str(f)],text=True).splitlines():
  a=line.split()
  if len(a)==3:
   try:result[a[2]]=int(a[0],16)
   except ValueError:pass
 return result
b,l=syms(be),syms(le)
assert b['__be_start']==l['__be_payload_start']==0x400000
assert b['__be_end']==l['__be_payload_end']<=l['__bss_start']
assert l['__image_end']<0x1000000
assert l['be_result']%64==0
assert (l['be_result']//4096)==((l['be_result']+383)//4096),'Report crosses mapped PTE'
assert (p/'be_payload_v40.c').read_bytes()==(p/'be_payload_v39.c').read_bytes()
assert (p/'ExecutionLoop_pi5_v40.c').read_bytes()==(p/'ExecutionLoop_pi5_v39.c').read_bytes()
mk=(p/'Makefile.v40').read_text()
assert '-mstrict-align' in mk
src=(p/'be_start_v40.S').read_text()
assert 'msr tpidr_el1,x13' in src
assert 'mrs x8,tpidr_el1' in src
assert 'str x18,[x11,#320]' in src
assert 'str x8,[x11,#328]' in src
for reg,off in [(14,128),(13,136),(12,144),(15,152),(16,160),(20,240),(24,272)]:
 assert f'str x{reg},[x11,#{off}]' in src
le_src=(p/'le_main_v40.c').read_text()
assert 'static uint8_t be_result[384] __attribute__((aligned(64)));' in le_src
for k in ('ELR FULL 64','FAR FULL 64','ESR FULL 64',
          '68K LIVE PC','68K LIVE A0','68K LIVE D1','68K LIVE D5'):
 assert f'hex("{k}"' in le_src
disasm=subprocess.check_output(['aarch64-linux-gnu-objdump','-d',
 '--start-address='+hex(b['be_exception_recover']),
 '--stop-address='+hex(b['be_exception_recover']+320),str(be)],text=True)
assert 'msr' in disasm and 'tpidr_el1' in disasm
assert 'mrs' in disasm and 'tpidr_el1' in disasm
assert re.search(r'str\s+x18,\s*\[x11,\s*#320\]',disasm)
assert re.search(r'str\s+x8,\s*\[x11,\s*#328\]',disasm)
print('PASS v40 exact BE execution-loop and payload source unchanged vs v39')
print('PASS v40 full ARM64 exception addresses and live 68K PC/A0/D1/D5 preserved')
print('PASS v40 384-byte 64-aligned LE status fits one 4K BE-mapped page')
print('PASS v40 native LE/BE memory layout disjoint, ELF symbols verified')
print('PASS v40 assembled exception uses TPIDR_EL1 to preserve guest A0')
print('SHA256',hashlib.sha256(img.read_bytes()).hexdigest())
print('PHYSICAL_KICKSTART_BOOT: unverified; v40 staged on Studio-Main only')
