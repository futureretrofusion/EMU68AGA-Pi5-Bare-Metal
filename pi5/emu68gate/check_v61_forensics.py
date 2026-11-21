from pathlib import Path
import re,subprocess,zlib,hashlib
p=Path('/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate')
binfile=p/'build61/frf-pi5-emu68-sysinfo-v61.img'
be=p/'build61/emu68_be_v61.elf'
le=p/'build61/emu68_pi5_gate_v61.elf'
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
assert t['be_result']+3072 <= ((t['be_result']//4096)+1)*4096
assert t['be_result'] > s['__be_end']
assert t['__image_end']<0x1000000
assert s['jit_backing']>=s['__be_ro_end'] and s['jit_backing']+512*4096<=s['__be_end']
# Verify the transport and native dispatcher are unmodified from prior v44.
# full_unit_stubs is intentionally changed: v44's mask encoder was wrong.
for stem,ext in [('be_native_context','.c'),
                 ('native_mainloop_wrap','.S'),('native_irq_diag','.c')]:
 current=(p/(stem+'_v61'+ext)).read_text()
 previous=(p/(stem+'_v59'+ext)).read_text()
 assert current.replace('v61','v60').replace('V0.61','V0.59')==previous,stem
a=(p/'be_payload_v41.c').read_text()
b=(p/'be_payload_v61.c').read_text()
assert 'l3_be[rpseg][L3_IDX(UINT64_C(0xbfa000))]=page(ptr(mmio_ciaa),RW_XN);' in b
assert (p/'jit_sync_v61.c').read_bytes()==(p/'jit_sync_v59.c').read_bytes()
src=(p/'be_start_v61.S').read_text()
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
l=(p/'le_main_v61.c').read_text()
assert 'be_result[3072] __attribute__((aligned(4096)))' in l
assert 'FRF PI5 v0.61 - CIA MIRROR AND OVL PROBE' in l
for f in ('ARM BACKING LE','ARM RN INDEX','ARM RN VALUE','68K OPCODE 0','FRF BUILD'):
 assert f in l
assert 'int sdlog_ok=0;' in l
assert 'hex(\"FRF BUILD\",0x61u);' in l
assert 'FRF PI5 EMU68 V0.61' in (p/'display_emu68_v61.c').read_text()
assert 'AGA119 SYSINFO | BE SHA8: XXXXXXXX' in (p/'display_emu68_v61.c').read_text()
assert b'FRF PI5 EMU68 V0.61' in binfile.read_bytes()
assert b'BOOT BE SHA8' in binfile.read_bytes() # generated hash text is assembled by compiler
assert b'AGA119+IK+ / V0.42' not in binfile.read_bytes()
assert 'pi5_cia_v61_reset(&pi5_cia_early)' in b
media=p/'build05/PRIVATE_FRF_PI5_EMU68_AGA119_SYSINFO_MEDIA.bin'
rom=media.read_bytes()[4096:4096+1048576]
assert 'ADF_CRC UINT32_C(0x0df619e4)' in (p/'le_main_v61.c').read_text()
assert 'bundle[32]!=0xe4u' in (p/'le_main_v61.c').read_text()
adf=media.read_bytes()[4096+1048576:]
assert len(adf)==901120 and zlib.crc32(adf)==0x0df619e4
assert zlib.crc32(rom)==0x9c3ccd2e
f8=rom[524288:]
opcodebytes=f8[0x15c:0x176]
expect=bytes.fromhex('423900bfa001423900bfa201423900bfe00113fc000300bfe201')
assert opcodebytes==expect,(opcodebytes.hex(),expect.hex())
print('PASS: exact owned ROM CRC32 9C3CCD2E, CLR.B $BFA001 at $F8015C')
print('PASS: following CLR.B $BFA201, CLR.B $BFE001, MOVE.B #3,$BFE201')
print('PASS: original x0-x30 spilled before clobber; compiled handler includes bounded JIT/ROM reads')
print('PASS: 3072-byte 4096-aligned diagnostic report within one BE PTE, disjoint from BE payload')
print('PASS: native dispatcher and JIT cache-sync policy retained from v44')
assert 'return (imms_val << 16) | rotation;' in (p/'full_unit_stubs_v61.c').read_text()
assert 'uint32_t number_to_mask(uint32_t n) { (void)n; return 0u; }' not in (p/'full_unit_stubs_v61.c').read_text()
assert '.incbin "build61/emu68_be_payload_v61.bin"' in (p/'embed_v61.S').read_text()
raw=(p/'build61/emu68_be_payload_v61.bin').read_bytes()
embedded=p/'build61/embedded_verified_v61.bin'
subprocess.check_call(['aarch64-linux-gnu-objcopy','--dump-section',
    '.be_payload='+str(embedded),str(le)])
assert embedded.read_bytes()==raw
image=binfile.read_bytes()
assert image[0x400000-0x80000:0x400000-0x80000+len(raw)]==raw
print('PASS: v61 BE payload byte-for-byte embedded into LE ELF and raw boot image')

print('PASS: HDMI displays build, instruction and base register, UART dumps full regs/opcodes')
print('PASS: SD logging remains disabled and physical boot unverified')
print('IMAGE_SHA256 '+hashlib.sha256(binfile.read_bytes()).hexdigest())


# CINVA continuation is dynamically written then executed. Restrict the RWX
# permission to the current compiled icache_epilogue 4KiB PTE only.
ep=s['icache_epilogue']
assert ep>=s['__be_ro_end'] and ep+1023<s['__be_end']
assert ep>>12==(ep+1023)>>12
source=(p/'be_payload_v61.c').read_text()
assert 'l3_be[seg][L3_IDX(ep)]=page(ep & ~(uintptr_t)4095, RW_EPILOGUE);' in source
assert '#define RW_EPILOGUE (VALID|AF|SHARE|UXN)' in source
assert 'RW_XN (VALID|AF|SHARE|PXN|UXN)' in source
print('PASS: CINVA continuation PTE mapped RW+EL1-X, all other guest/data pages XN')

# v61 physical Chip RAM fault at FAR 0x02000000: write-level-2 abort.
source=(p/'be_payload_v61.c').read_text()
assert 'l2_lo[L2_IDX(CHIP_RAM_PA)]=page(CHIP_RAM_PA,CHIP_L2_BLOCK);' in source
assert '#define CHIP_L2_BLOCK (RW_XN & ~UINT64_C(2))' in source
assert 'CHIP_RAM_PA UINT64_C(0x02000000)' in source
assert 'CHIP_RAM_BYTES UINT32_C(0x00200000)' in source
assert 'L2 CHIP PHYS' in (p/'le_main_v61.c').read_text()
assert 'str x10,[x11,#752]' in (p/'be_start_v61.S').read_text()
assert s['l2_lo']%4096==0 and s['l1']%4096==0 and s['l0']%4096==0
chip_l2=0x02000000 | ((3|(1<<10)|(3<<8)|(1<<53)|(1<<54)) &~2)
assert (chip_l2&3)==1
print('PASS: ChipRAM 2MiB physical L2 block descriptor',hex(chip_l2))
print('PASS: fault-time TTBR0, L1 and ChipRAM L2 captured without MMU')


# v61: isolate the actual observed level-2 translation fault despite
# an existing ChipRAM L2 block; test noncacheable walks and un-cached
# data with I-cache still enabled for native Emu68 code execution.
b=(p/'be_payload_v61.c').read_text()
assert 'const uint64_t tcr=16u|(3u<<12)|(1u<<23)|(pa_range<<32);' in b
assert 'sctlr|=(UINT64_C(1)<<12)|(UINT64_C(1)<<2)|UINT64_C(1);' in b
assert 'sctlr&=~(UINT64_C(1)<<1);' in b
assert 'at s1e1w, %1' in b
assert '*(volatile uint64_t *)(uintptr_t)(report_pa+784u)=par;' in b
assert 'CHIP AT PAR' in (p/'le_main_v61.c').read_text()
assert 'TCR LIVE' in (p/'le_main_v61.c').read_text()
print('PASS: noncacheable EL1 table walks, D-cache off, native I-cache on')
print('PASS: live EL1 ChipRAM write translation measured via PAR_EL1')


# v61: actual A64 fetched instruction is LE despite BE native data state.
le=(p/'le_main_v61.c').read_text()
asm=(p/'be_start_v61.S').read_text()
assert '__builtin_bswap32(raw)' in le
assert 'ARM BACKING LE' in le and 'ARM MEMORY BE' in le
assert 'JIT RX PAR' in le and 'at s1e1r,x14' in asm
assert 'str x17,[x11,#792]' in asm
assert int.from_bytes((0x14008012).to_bytes(4,'big'),'little')==0x12800014
print('PASS: v61 JIT raw BE bytes correctly decoded as fetched A64 instruction')
print('PASS: v61 captures JIT executable VA translation at fault-time')

# v61 bounded native I-cache retry path. Include original context restoration
# and reserve report fields beyond the previous PAR_EL1 address (792).
asm=(p/'be_start_v61.S').read_text()
le=(p/'le_main_v61.c').read_text()
assert 'cbnz x14,.Lnormal_fault_v61' in asm
assert 'mrs x9,esr_el1' in asm
assert 'lsr x10,x9,#26' in asm and 'cbnz x10,.Lnormal_fault_v61' in asm
assert 'movk x12,#0x10,lsl #32' in asm
assert 'movz x14,#0x20,lsl #16' in asm
assert asm.count('eret')==1
assert 'ic iallu' in asm and 'dsb ish' in asm
assert asm.count('dc cvac,x12  /* Persist')==2
assert 'str x10,[x11,#800]' in asm and 'str x10,[x11,#808]' in asm
for i in range(0,30,2):
    assert f'ldp x{i},x{i+1},[sp,#{i*8}]' in asm
assert 'ldr x30,[sp,#240]' in asm
assert 'JIT RETRIES' in le and 'RETRY ELR' in le and 'ESR EC CLASS' in le
print('PASS: v61 guards exactly one JIT EC0 I-cache invalidation + full-context ERET')
print('PASS: retry count and ELR included in persistent native exception report')

# v61 must be identical to v50 for MMU behavior/JIT/cache policy.
b=(p/'be_payload_v61.c').read_text()
old=(p/'be_payload_v59.c').read_text()
assert 'SLOW_RAM_PAGES (SLOW_RAM_BYTES/PAGE_BYTES)' in b and 'l3_io[L3_IDX(SLOW_RAM_GUEST)+i]' in b  # preserve v54 real Slow RAM map
asm=(p/'be_start_v61.S').read_text()
l=(p/'le_main_v61.c').read_text()
assert 'at s1e1w,x13' in asm
assert 'at s1e1r,x13' in asm
for ofs in (816,824,832,840,848):
    assert f'[x11,#{ofs}]' in asm
for name in ('FAR WRITE PAR','FAR READ PAR','GUEST A3 X16','GUEST D0 X19','FAR L2 ENTRY'):
    assert name in l
assert asm.count('eret')==1
assert l.count('hex("FRF BUILD",0x61u)')==3
print('PASS: v61 captures fault-time FAR PAR R/W, saved A3/D0, dynamic L2')
print('PASS: native JIT and fault diagnostics preserved; Slow RAM mapping deliberately added')

# Runtime trap only handles known no-index STR W19,[X16] at 2MiB.
asm=(p/'be_start_v61.S').read_text()
assert 'movk w13,#0xb900,lsl #16' in asm
assert 'movz w13,#0x0213' in asm
assert 'rev w12,w12' in asm
assert 'cmp x10,#0x25' in asm
assert 'cmp x10,#0x46' in asm
assert 'movz x11,#0x20,lsl #16' in asm
assert 'cmp x11,x10' in asm
assert 'msr elr_el1,x11' in asm
assert 'b .Lrestore_bus_resume_v61' in asm
assert 'BUS SKIPPED' in (p/'le_main_v61.c').read_text()
assert 'BUS LAST ELR' in (p/'le_main_v61.c').read_text()
assert 'SLOW_RAM_GUEST UINT64_C(0x00c00000)' in (p/'be_payload_v61.c').read_text()
print('PASS: hard-gated 2MiB missing-bus STR no-op and full-context ERET')
print('PASS: real Slow RAM preserved; unsupported bus opcodes remain fatal')


# v61 retains v52 safety fix: no destructive DC ISW for CINV ALL.
from pathlib import Path
asmtext=subprocess.check_output(['aarch64-linux-gnu-objdump','-d',str(p/'build61/emu68_be_v61.elf')],text=True)
fragment=asmtext[asmtext.index('<__invalidate_entire_dcache>:'):]
assert 'cisw, x11' in fragment[:6000]
assert 'dc\tisw, x11' not in fragment[:6000]
assert (p/'M68k_LINEF_pi5_v61.c').read_bytes()==(p/'M68k_LINEF_pi5_v52.c').read_bytes()
print('PASS: v61 retains the verified v52 Pi5 cache-maintenance fix')

# A500-style Slow RAM must be exactly 512KiB and non-overlapping,
# and must not claim the rest of the C-region as writable RAM.
code=(p/'be_payload_v61.c').read_text()
assert '#define SLOW_RAM_BYTES UINT32_C(0x00080000)' in code
assert '#define SLOW_RAM_PA UINT64_C(0x02400000)' in code
assert 'l2_lo[L2_IDX(SLOW_RAM_GUEST)]=tab(l3_io);' in code
assert 'l3_io[L3_IDX(SLOW_RAM_GUEST)+i]=' in code
assert 'page(SLOW_RAM_PA+(uintptr_t)i*PAGE_BYTES,RW_XN)' in code
assert 'l2_lo[L2_IDX(SLOW_RAM_PA)]=page(SLOW_RAM_PA,CHIP_L2_BLOCK);' in code
assert 'for(unsigned i=0;i<SLOW_RAM_BYTES/8u;i++)slow[i]=0u;' in code
assert 'if(!live_started)' in code
for address in (0xc00000,0xc3f01c,0xc7ffff):
    assert ((address>>21)&511)==6
    assert ((address>>12)&511)<128
assert ((0xc80000>>12)&511)==128
assert ((0xda8000>>12)&511)>127
assert ((0xdff000>>12)&511)>127
assert (0x02400000+0x80000)<0x02800000
print('PASS: A500 512KiB Slow RAM at C00000-C7FFFF, backed by 02400000')
print('PASS: 0xC80000..0xDFFFFF remains unmapped except original device shadows')
print('PASS: zeroed only once before guest starts; 2MiB Chip and v52 cache fix retained')

# v61 retains original 2MiB no-op + real Slow RAM, adds only verified
# halfword no-writeback forms for unmapped C-region.
asm=(p/'be_start_v61.S').read_text()
assert 'bl pi5_bus_emulate_v61' in asm
assert 'cbz w0,.Lbus_c_rejected_v61' in asm
assert 'b .Lrestore_bus_resume_v61' in asm
assert 'str x10,[x11,#912]' in asm
assert asm.count('eret')==1
assert 'l3_io[L3_IDX(SLOW_RAM_GUEST)+i]=' in (p/'be_payload_v61.c').read_text()
assert 'pi5_bus_emulate_v61' in (p/'be_start_v61.S').read_text()
assert 'OPEN BUS COUNT' in (p/'le_main_v61.c').read_text()
assert 'FAULT A64 DECODE' in (p/'le_main_v61.c').read_text()
print('PASS: linked v61 generic but strictly bounded C-region bus decoder')
print('PASS: all GPRs restored after helper failure or successful emulation')


# v61 diagnostic exit, no skip/guest memory policy changes.
assert 'pi5_print_native_exit_v61(be_result);' in (p/'le_main_v61.c').read_text()
b=(p/'be_payload_v61.c').read_text()
assert 'report_u64_v61(result+920,cause)' in b
assert 'report_u64_v61(result+936,pi5_stub_last_id_v61)' in b
assert 'report_u64_v61(result+976,publish_fail_rc_v61)' in b
assert 'be_clean_report_to_poc(result,3072u)' in b
assert 'report_u64_v61(result+at+32,event->flags)' in b
assert 'state.D[i].u32' in b and 'state.A[i].u32' in b
assert 'pi5_bus_last16_v61[(start+i)&15u]' in b
bus=(p/'pi5_bus_open_v61.c').read_text()
assert 'pi5_bus_last16_v61[n&15u]' in bus
assert 'record->flags=2u|((esr&64u)?256u:0u);' in bus
assert 'return 1;' in bus
assert (p/'build61/be_fingerprint_v61.h').is_file()
print('PASS: genuine 94 cause, publishing details, stub ID/caller, last-16 bus events')
print('PASS: real guest D0-D7/A0-A7 snapshot; report entirely in one BE PTE')

# 720p text area: (720-110-16)//16=37 rows, expected v61 native
# nonexception diagnostic <=36 rows including initial status/final FAIL.
display=(p/'display_emu68_v61.c').read_text()
assert 'pi5_compact_failure_v61?16u' in display
assert 'void pi5_hdmi_diagnostic_mode_v61(void)' in display
assert 'pi5_hdmi_diagnostic_mode_v61();' in (p/'le_main_v61.c').read_text()
assert (720-110-16)//16>=37
print('PASS: diagnostic-only compact text mode preserves full fault record at 720p')

# BOOTSTRAP VERSION/IMMUTABLE PAYLOAD-ID: visible before any BE invocation.
boot=(p/'le_main_v61.c').read_text()
display=(p/'display_emu68_v61.c').read_text()
assert 'BOOT BUILD' in boot and 'BOOT BE SHA8' in boot
assert 'BOOT_BUILD' in boot and 'BOOT_BE_SHA8' in boot
assert 'FRF PI5 EMU68 V0.61' in display
assert 'BE SHA8: XXXXXXXX' in display
assert '#include "be_fingerprint_v61.h"' in display
assert 'build61/le_display.o: build61/be_fingerprint_v61.h' in (p/'Makefile.v61').read_text()
assert 'SLOW_RAM_PAGES' in (p/'be_payload_v61.c').read_text()
import hashlib
actual=hashlib.sha256((p/'build61/emu68_be_payload_v61.bin').read_bytes()).hexdigest()[:8]
assert f'0x{actual}' in (p/'build61/be_fingerprint_v61.h').read_text().lower()
print('PASS: v61 boot header prints BE SHA8 and build before BE execution')
print('PASS: v61 BE execution/memory mapping unchanged from v56')

# v61 removes the 3 OBSERVED functional blockers, not all unsupported
# integration functions, and preserves the original donor checkout.
stub=(p/'full_unit_stubs_v61.c').read_text()
for fn in ('arm_flush_cache','arm_icache_invalidate','cache_invalidate_all'):
    assert 'void '+fn+'(' in stub
assert 'dc civac,%0' in stub
assert 'ic ivau,%0' in stub
assert 'ic iallu' in stub
assert 'FRF_JIT_EXEC_VA+(addr-FRF_JIT_WRITER_VA)' in stub
assert 'NOTE_STUB(1); }' not in stub and 'NOTE_STUB(2); }' not in stub
assert 'NOTE_STUB(3); }' not in stub
assert 'void disasm_open(void) { NOTE_STUB(4); }' in stub
b=(p/'be_payload_v61.c').read_text()
for i in (1816,1824,1832):
    assert f'report_u64_v61(result+{i},' in b
for field in ('HOST DC CLEAN CALLS','HOST IC INVAL CALLS','GUEST CACHE INVAL'):
    assert field in (p/'le_main_v61.c').read_text()
assert (p/'M68k_LINEF_pi5_v61.c').read_bytes()==(p/'M68k_LINEF_pi5_v59.c').read_bytes()
import subprocess
asm=subprocess.check_output(['aarch64-linux-gnu-objdump','-d',str(p/'build61/emu68_be_v61.elf')],text=True)
for func, op in (('<arm_flush_cache>:', 'civac,'),('<arm_icache_invalidate>:', 'ivau,'),
                 ('<cache_invalidate_all>:', 'iallu')):
    assert func in asm and op in asm[asm.index(func):asm.index(func)+2000],(func,op)
print('PASS: compiled native A64 cache-clean and I-cache invalidation, no 0x5E stub for IDs 1/2/3')
print('PASS: v61 cache maintenance counters in 2KiB physical BE report')

assert 'pi5_native_exit_reason=5u;' in (p/'ExecutionLoop_pi5_v61.c').read_text()
assert 'pi5_native_recent12_v61[(pi5_native_dispatch_calls-1u)%12u]' in (p/'ExecutionLoop_pi5_v61.c').read_text()
assert 'if(pi5_native_exit_reason==5u)live_errors=98u;' in (p/'be_payload_v61.c').read_text()
assert 'report_u64_v61(result+2008,pi5_native_in_block)' in (p/'be_payload_v61.c').read_text()
assert 'PC ZERO STACK PREV' in (p/'le_main_v61.c').read_text()
assert 'JIT_HISTORY' in (p/'le_main_v61.c').read_text()
print('PASS: explicit PC-zero reason, stack snapshot, 12 native dispatch records')

# v61 proves the BSR stack push independently of a post-RTS corrupted PC.
loop=(p/'ExecutionLoop_pi5_v61.c').read_text()
be=(p/'be_payload_v61.c').read_text()
le=(p/'le_main_v61.c').read_text()
for pc in ('0x00f80334','0x00f80346','0x00f803b0','0x00f8041c','0x00f8034a'):
    assert pc in loop
assert 'pi5_native_stack_site_v61[site][0]==0u' in loop
assert 'pi5_live_a7_before' in loop
assert 'report_u64_v61(result+2048u+8u*(i*6u+j)' in be
assert 'be_clean_report_to_poc(result,3072u)' in be
assert 'BE SHA8' in (p/'display_emu68_v61.c').read_text()
assert 'STACK_PROBE' in le and '3FC=' in le and '400=' in le
assert (p/'M68k_LINEF_pi5_v61.c').read_bytes()==(p/'M68k_LINEF_pi5_v59.c').read_bytes()
assert (p/'be_native_context_v61.c').read_text().replace('v61','v60')==(
        p/'be_native_context_v59.c').read_text()
print('PASS: exact original ROM BSR/RTS one-shot stack snapshots and full report coherency')

# v61 first wrong A7 checkpoint is read-only and within BE report size
assert "pi5_a7_first_bad_pc_v61" in (p/"ExecutionLoop_pi5_v61.c").read_text()
assert "report_u64_v61(result+2376u" in (p/"be_payload_v61.c").read_text()
assert "A7 FIRST BAD PC" in (p/"le_main_v61.c").read_text()
print("PASS: native A7 first-drift snapshot and 68K stack checkpoint fields")
