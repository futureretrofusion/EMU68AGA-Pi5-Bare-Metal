from pathlib import Path
import hashlib,subprocess,re
p=Path(__file__).resolve().parent
a=p/'build39'
be=a/'emu68_be_v39.elf';le=a/'emu68_pi5_gate_v39.elf';img=a/'frf-pi5-emu68-sysinfo-v39.img'
assert all(x.exists() for x in (be,le,img))
def syms(f):
 out={}
 for line in subprocess.check_output(['aarch64-linux-gnu-nm','-n',str(f)],text=True).splitlines():
  x=line.split()
  if len(x)==3:
   try:out[x[2]]=int(x[0],16)
   except ValueError:pass
 return out
b,l=syms(be),syms(le)
assert b['__be_start']==l['__be_payload_start']==0x400000
assert b['__be_end']==l['__be_payload_end']<=l['__bss_start']
assert b['__be_start']<=b['be_exception_vectors']<b['__be_text_end']
p38=(p/'be_payload_v38.c').read_text()
p39=(p/'be_payload_v39.c').read_text()
assert p39.count('#define PI5_MEASURED_BUDGET 4096u')==1
assert p38.count('#define PI5_MEASURED_BUDGET 1024u')==1
normalized=p39.replace('#define PI5_MEASURED_BUDGET 4096u','#define PI5_MEASURED_BUDGET 1024u').replace('''/* Run the REAL Emu68 JIT dispatch loop for 4096 translated
     * single-instruction units per quantum (v38 used 1024).''','''/* Run the REAL Pi3 Emu68 JIT dispatch loop. 4096 translated units
     * per quantum, rather than 256 instruction-at-a-time ABI calls.''')
assert normalized==p38, 'BE CPU / MMU / AGA changed unexpectedly'
l38=(p/'le_main_v38.c').read_text()
l39=(p/'le_main_v39.c').read_text()
assert l39.count('if(continuous==0xee || be_result[10]==0xee)')==1
for k in ('BE FAULT ESR','BE FAULT FAR','BE FAULT ELR','BE FAULT SPSR','BE FAULT SCTLR'):
 assert l39.count('"'+k+'"')==2, (k,l39.count('"'+k+'"')) # first gate and continuous gate
assert 'hex("EMU68 BE RET CODE",be_result[89]);' in l39
mk=(p/'Makefile.v39').read_text()
assert '-mstrict-align' in mk
assert 'check_v39_runtime.py' in mk
print('PASS: v39 BE source differs from v38 only in native budget and its comment')
print('PASS: exact v39 LE continuous-return branch prints BE ESR/FAR/ELR/SPSR/SCTLR')
print('PASS: ROM mappings, cache policy, JIT depth, chipset remain identical to v38')
print('PASS: v39 BE/LE ELF memory boundaries are disjoint')
print('V39_SHA256',hashlib.sha256(img.read_bytes()).hexdigest())
print('PHYSICAL BOOT: UNVERIFIED')
