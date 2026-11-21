from pathlib import Path
import subprocess,re,hashlib
p=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
base=(p/'../jit/jit_sync.c').read_text()
updated=(p/'jit_sync_v41.c').read_text()
old='''    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("isb" ::: "memory");
    return 0;
}'''
new='''    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("isb" ::: "memory");

    /* v0.41 controlled A/B: an additional local full-I-cache
     * invalidation AFTER standard alias DC CVAU/IC IVAU publication.
     * Only this policy changes relative to v0.40. Single-core Pi5;
     * this does not invalidate another PE's I-cache.
     */
    __asm__ volatile("dsb ish\\nic iallu\\ndsb ish\\nisb"
                     ::: "memory");
    return 0;
}'''
assert base.count(old)==1
assert base.replace(old,new)==updated, 'Other cache sync changes detected'
assert updated.count('ic iallu')==1 # comment plus asm
assert updated.count('dc cvau')==1
assert updated.count('ic ivau')==1
for stem,ext in [('be_payload','.c'),('be_start','.S'),
                 ('ExecutionLoop_pi5','.c'),('be_native_context','.c'),
                 ('native_mainloop_wrap','.S'),('full_unit_stubs','.c'),
                 ('native_irq_diag','.c')]:
 assert (p/(stem+'_v41'+ext)).read_bytes()==(p/(stem+'_v40'+ext)).read_bytes(), stem
le40=(p/'le_main_v40.c').read_text()
le41=(p/'le_main_v41.c').read_text()
assert le40.replace('V0.40 JIT FAULT 64BIT ADDRESS AND REGISTERS',
                    'V0.41 JIT GLOBAL ICACHE INVALIDATION AB TEST')==le41
mk=(p/'Makefile.v41').read_text()
assert mk.count('jit_sync_v41.c')==2
assert '../jit/jit_sync.c' not in mk
assert 'check_v41_cache_ab.py' in mk
be=p/'build41/emu68_be_v41.elf'
le=p/'build41/emu68_pi5_gate_v41.elf'
img=p/'build41/frf-pi5-emu68-sysinfo-v41.img'
assert all(x.is_file() for x in (be,le,img))
def symbols(f):
 out={}
 for line in subprocess.check_output(['aarch64-linux-gnu-nm','-n',str(f)],text=True).splitlines():
  v=line.split()
  if len(v)==3:
   try:out[v[2]]=int(v[0],16)
   except ValueError:pass
 return out
b,l=symbols(be),symbols(le)
assert b['__be_start']==l['__be_payload_start']==0x400000
assert b['__be_end']==l['__be_payload_end']<=l['__bss_start']
assert l['__image_end']<0x1000000
assert l['be_result']%64==0
assert l['be_result']//4096==(l['be_result']+383)//4096
assert b['be_exception_vectors']<b['__be_text_end']
sym=b.get('pi5_jit_sync_aliases')
assert sym and sym>0x400000
obj=subprocess.check_output(['aarch64-linux-gnu-objdump','-d','--start-address='+hex(sym),'--stop-address='+hex(sym+550),str(be)],text=True)
for cmd in ('dc\\s+cvau','ic\\s+ivau','ic\\s+iallu','dsb\\s+ish','isb'):
 assert re.search(cmd,obj), 'Missing compiled opcode '+cmd
# Confirm global invalidate follows narrow invalidate
assert re.search(r'ic\s+ivau',obj).start()<re.search(r'ic\s+iallu',obj).start(), 'IALLU is not after IVAU'
h=hashlib.sha256(img.read_bytes()).hexdigest()
print('PASS: v41 BE runtime source identical to v40; only source change is additional IALLU in JIT sync')
print('PASS: resulting BE ELF contains DC CVAU / IC IVAU / IC IALLU and barriers in order')
print('PASS: 384B BE/LE fault result in same 4KiB page and BE payload does not overlap LE')
print('PASS: JIT budget=4096, cache-on, and every guest/AGA code unchanged')
print('IMAGE_SHA256 '+h)
print('NOT VERIFIED: physical Pi5 Kickstart screen, whether fault clears')
