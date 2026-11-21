from pathlib import Path
p=Path(__file__).resolve().parent
s=(p/'be_payload_v116.c').read_text()
start=s.index('static void live_start(void)')
end=s.index('static int live_slice(',start)
chunk=s[start:end]
assert chunk.count('M68K_InitializeCache();')==1, 'cache init must happen only once during live_start'
q=chunk.index('    M68K_InitializeCache();')
before=chunk[:q]
after=chunk[q:]
assert before.rfind('    allocated=WRITER_VA;') < q and before.rfind('    allocated=WRITER_VA;')>=0
assert before.rfind('    heap_used=0u;') < q and before.rfind('    heap_used=0u;')>=0
assert 'heap_used=0u;' not in after and 'allocated=WRITER_VA;' not in after
# normal allocation recycling must reset first, THEN re-initialize.
slice=s[end:s.index('void *tlsf_malloc(',end)]
assert 'allocated=WRITER_VA;\n            heap_used=0u;\n            state.JIT_UNIT_COUNT=0u;\n            M68K_InitializeCache();' in slice
t=(p/'M68k_Translator_pi5_v116.c').read_text()
assert 'while(1) asm volatile("wfi")' not in t and 'while(1);' not in t
for c in ('#0x116','#0x117','#0x118','#0x119'):assert 'brk '+c in t
print('PASS: Pi5 v116 local_state allocated once before exit blocks, bump pointers preserved; 4 fatal translator paths are diagnosable')
