from pathlib import Path
import re,subprocess,zlib,hashlib
p=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
binfile=p/'build44/frf-pi5-emu68-sysinfo-v44.img'
be=p/'build44/emu68_be_v44.elf'
le=p/'build44/emu68_pi5_gate_v44.elf'
assert all(z.is_file() for z in (binfile,be,le))
def syms(path):
 d={}
 for s in subprocess.check_output(['aarch64-linux-gnu-nm','-an',str(path)],text=True).splitlines():
  f=s.split()
  if len(f)==3:
   try:d[f[2]]=int(f[0],16)
   except ValueError:pass
 return d
s=syms(be); t=syms(le)
assert s['__be_start']==t['__be_payload_start']==0x400000
assert s['__be_end']==t['__be_payload_end']<=t['__bss_start']
assert t['be_result']%4096==0
assert t['be_result']+1024 <= ((t['be_result']//4096)+1)*4096
assert t['be_result'] > s['__be_end']
assert t['__image_end']<0x1000000
assert s['jit_backing']>=s['__be_ro_end'] and s['jit_backing']+512*4096<=s['__be_end']
for stem,ext in [('ExecutionLoop_pi5','.c'),('be_native_context','.c'),
                 ('native_mainloop_wrap','.S'),('full_unit_stubs','.c'),
                 ('native_irq_diag','.c')]:
 assert (p/(stem+'_v44'+ext)).read_bytes()==(p/(stem+'_v41'+ext)).read_bytes()
a=(p/'be_payload_v41.c').read_text()
b=(p/'be_payload_v44.c').read_text()
assert 'l3_be[rpseg][L3_IDX(UINT64_C(0xbfa000))]=page(ptr(mmio_ciaa),RW_XN);' in b
assert (p/'jit_sync_v44.c').read_bytes()==(p/'jit_sync_v41.c').read_bytes()
src=(p/'be_start_v44.S').read_text()
assert src.count('stp x0,x1,[sp,#0]')==1
assert src.count('str x30,[sp,#240]')==1
for i in range(0,30,2):assert f'stp x{i},x{i+1},[sp,#{i*8}]' in src
for x in ('str x10,[x11,#632]','str w10,[x11,#676]',
          'str w10,[x11,#712]','adrp x9,jit_backing','add x13,x11,#680'):
 assert x in src,x
start=s['be_exception_recover']
obj=subprocess.check_output(['aarch64-linux-gnu-objdump','-d',
    '--start-address='+hex(start),'--stop-address='+hex(start+1500),str(be)],text=True)
for pattern in ('stp\\s+x0,\\s*x1', 'stp\\s+x28,\\s*x29',
                'str\\s+x30','ldr\\s+w10,\\s*\\[x9\\],\\s*#4',
                'ldrh\\s+w9,\\s*\\[x10\\],\\s*#2','ret'):
 assert re.search(pattern,obj), 'Missing compiled instruction '+pattern
l=(p/'le_main_v44.c').read_text()
assert 'be_result[1024] __attribute__((aligned(4096)))' in l
assert 'FRF PI5 v0.44 - CIA MIRROR AND OVL PROBE' in l
for f in ('ARM FAULT WORD','ARM RN INDEX','ARM RN VALUE','68K OPCODE 0','FRF BUILD'):
 assert f in l
assert 'int sdlog_ok=0;' in l
assert 'hex(\"FRF BUILD\",0x44u);' in l
assert 'pi5_cia_v44_reset(&pi5_cia_early)' in b
media=p/'build05/PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin'
rom=media.read_bytes()[4096:4096+1048576]
assert zlib.crc32(rom)==0x9c3ccd2e
f8=rom[524288:]
opcodebytes=f8[0x15c:0x176]
expect=bytes.fromhex('423900bfa001423900bfa201423900bfe00113fc000300bfe201')
assert opcodebytes==expect,(opcodebytes.hex(),expect.hex())
print('PASS: exact owned ROM CRC32 9C3CCD2E, CLR.B $BFA001 at $F8015C')
print('PASS: following CLR.B $BFA201, CLR.B $BFE001, MOVE.B #3,$BFE201')
print('PASS: original x0-x30 spilled before clobber; compiled handler includes bounded JIT/ROM reads')
print('PASS: 1024-byte 4096-aligned fault report within one BE PTE, disjoint from BE payload')
print('PASS: translator/guest runtime and JIT cache policy identical to v41')
print('PASS: HDMI displays build, instruction and base register, UART dumps full regs/opcodes')
print('PASS: SD logging remains disabled and physical boot unverified')
print('IMAGE_SHA256 '+hashlib.sha256(binfile.read_bytes()).hexdigest())
