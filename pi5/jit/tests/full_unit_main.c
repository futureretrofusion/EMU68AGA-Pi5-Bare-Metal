/* SPDX-License-Identifier: MIT
 * QEMU BE Emu68 M68K_GetTranslationUnit integration harness.
 * The original AGA 1.119 translator / opcode emitters / CRC algorithms are
 * linked. Test-only Linux memory mapping, allocator and console shims replace
 * bare-metal hardware; NOT the Pi5 boot runtime.
 */
#include <stddef.h>
#include <stdint.h>
#include "M68k.h"
#include "cache.h"
#include "jit_sync.h"
#include "jit_address.h"

#define MAP_SHARED 1L
#define MAP_PRIVATE 2L
#define MAP_ANONYMOUS 0x20L
#define MAP_FIXED_NOREPLACE 0x100000L
#define PROT_RW 3L
#define PROT_RX 5L
#define PAGE 4096L
#define ARENA_SIZE (1024L*1024L)
#define SOURCE_ADDR 0x10010000UL
#define WRITER_ADDR 0x20000000UL
#define EXEC_ADDR 0x1020000000ULL
#define EXEC_ALIAS_BIT 0x1000000000ULL

static long syscall6(long n,long a,long b,long c,long d,long e,long f) {
    register long x0 asm("x0")=a, x1 asm("x1")=b, x2 asm("x2")=c,
                  x3 asm("x3")=d, x4 asm("x4")=e, x5 asm("x5")=f,
                  x8 asm("x8")=n;
    __asm__ volatile("svc #0":"+r"(x0):"r"(x1),"r"(x2),"r"(x3),
                     "r"(x4),"r"(x5),"r"(x8):"memory","cc");
    return x0;
}
static void write_out(const char *s,size_t n) {
    (void)syscall6(64,1,(long)(uintptr_t)s,(long)n,0,0,0);
}
#define SAY(s) write_out(s,sizeof(s)-1u)
static void hex32(uint32_t value) {
    static const char digit[]="0123456789abcdef";
    char hex[11]={'0','x','0','0','0','0','0','0','0','0','\n'};
    for(unsigned i=0;i<8;i++) hex[9-i]=digit[(value>>(i*4u))&15u];
    write_out(hex,sizeof(hex));
}

static int err(long ret) { return ret < 0 && ret >= -4095; }

static pi5_jit_region_t jit_region;
static uintptr_t alloc_end;
static uintptr_t alloc_start;
static uintptr_t normal_next;
static unsigned jit_freed;
static uint8_t normal_heap[65536] __attribute__((aligned(64)));
static struct M68KState state;
struct M68KState *__m68k_state = &state;
void *jit_tlsf=(void*)1;
void *tlsf=(void*)2;
int debug_not_implemented=0;
static int jit_sync_fail=0;

static void zero(void *out,size_t n) {
    unsigned char *p=out;
    for(size_t i=0;i<n;i++) p[i]=0;
}
void *tlsf_malloc(void *pool,uintptr_t n) {
    (void)pool;
    uintptr_t size=(n+63u)&~(uintptr_t)63u;
    if (normal_next > sizeof(normal_heap) ||
        size > sizeof(normal_heap)-normal_next) return NULL;
    void *p=normal_heap+normal_next; normal_next+=size;zero(p,size);return p;
}
void *tlsf_malloc_aligned(void *pool,uintptr_t n,uintptr_t align) {
    (void)pool;
    if (align != 64u || n>ARENA_SIZE) return NULL;
    uintptr_t ptr=(alloc_end+63u)&~(uintptr_t)63u;
    if (ptr < alloc_start || ptr > alloc_start+ARENA_SIZE ||
        n>alloc_start+ARENA_SIZE-ptr) return NULL;
    alloc_end=ptr+((n+63u)&~(uintptr_t)63u);
    zero((void*)ptr,n);
    return (void*)ptr;
}
void *tlsf_realloc(void *pool,void *ptr,uintptr_t n) {
    (void)pool;
    if (!ptr || n>16384u) return NULL;
    /* Test-only arena retains exact VA across an Emu68 shrink. */
    return ptr;
}
void tlsf_free(void *pool,void *ptr) { (void)pool;(void)ptr;jit_freed++; }
uintptr_t tlsf_get_free_size(void *pool) {
    (void)pool;return alloc_start+ARENA_SIZE-alloc_end;
}
void LRU_InvalidateByM68kAddress(uint32_t addr) { (void)addr; }
void M68K_PrintContext(void *ctx) {(void)ctx;}
void kprintf(const char *fmt,...) { (void)fmt; }

/* Existing 1.119 cache-backed read API, replaced by direct 1:1 mapped
 * test RAM only. MMIO, faults and cache generations belong in later BSP.
 */
uint8_t cache_read_8(enum CacheType type,uint32_t addr) {
    (void)type;return *(volatile uint8_t *)(uintptr_t)addr;
}
uint16_t cache_read_16(enum CacheType type,uint32_t addr) {
    (void)type;return *(volatile uint16_t *)(uintptr_t)addr;
}
uint32_t cache_read_32(enum CacheType type,uint32_t addr) {
    (void)type;return *(volatile uint32_t *)(uintptr_t)addr;
}
uint64_t cache_read_64(enum CacheType type,uint32_t addr) {
    (void)type;return *(volatile uint64_t *)(uintptr_t)addr;
}
void arm_flush_dcache_for_jit(uintptr_t write_addr,uint32_t size) {
    (void)write_addr;(void)size; /* sync occurs in the matched callback */
}
void arm_flush_icache_for_jit(uintptr_t exec_addr,uint32_t size) {
    void *out=NULL;
    uintptr_t writer=exec_addr & ~EXEC_ALIAS_BIT;
    if (pi5_jit_publish_code(&jit_region,(void*)writer,size,1,&out)!=0 ||
        (uintptr_t)out!=exec_addr) jit_sync_fail=1;
}

typedef struct { uint32_t d0,d1,pc,sr; uint64_t insns; } capture_t;
extern void pi5_run_emulated_block(void *entry,uint32_t pc,capture_t *out);
extern void M68K_InitializeCache(void);
extern struct M68KTranslationUnit *M68K_GetTranslationUnit(uint16_t*);
extern struct M68KTranslationUnit *M68K_VerifyUnitCRC32(struct M68KTranslationUnit*);

static int initialize(void) {
    long fd=syscall6(279,(long)(uintptr_t)"frf-pi5-jit-unit",0,0,0,0,0);
    if(err(fd)) { SAY("FAIL: memfd_create\n");return 1; }
    if(err(syscall6(46,fd,ARENA_SIZE,0,0,0,0))) {
        SAY("FAIL: ftruncate\n");return 2;
    }
    long w=syscall6(222,WRITER_ADDR,ARENA_SIZE,PROT_RW,
                    MAP_SHARED|MAP_FIXED_NOREPLACE,fd,0);
    long x=syscall6(222,EXEC_ADDR,ARENA_SIZE,PROT_RX,
                    MAP_SHARED|MAP_FIXED_NOREPLACE,fd,0);
    long m=syscall6(222,SOURCE_ADDR,PAGE,PROT_RW,
                    MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(w!=(long)WRITER_ADDR || x!=(long)EXEC_ADDR || m!=(long)SOURCE_ADDR) {
        SAY("FAIL: fixed 68K RW / JIT RX mapping\n");return 3;
    }
    if (pi5_jit_region_init(&jit_region,w,x,ARENA_SIZE,PAGE,1)) {
        SAY("FAIL: Pi5 JIT alias contract\n");return 4;
    }
    alloc_start=WRITER_ADDR;
    alloc_end=alloc_start;
    zero(&state,sizeof(state));
    state.JIT_CONTROL=(4u<<JCCB_INSN_DEPTH);
    state.JIT_CONTROL2=0u; /* 0 flag-scan depth; still tests actual flags */
    M68K_InitializeCache();
    return 0;
}
static uint16_t *source(void) { return (uint16_t *)(uintptr_t)SOURCE_ADDR; }
static int expect_block(uint32_t expected_d0,uint32_t expected_d1,uint32_t nzvc) {
    struct M68KTranslationUnit *unit=M68K_GetTranslationUnit(source());
    if(!unit) { SAY("FAIL: no translation unit\n");return 10; }
    if(unit->mt_M68kAddress!=(uint32_t)SOURCE_ADDR ||
       unit->mt_M68kInsnCnt!=4 || unit->mt_ARMInsnCnt==0) {
        SAY("FAIL: bad unit metadata\n");return 11;
    }
    if((uintptr_t)unit->mt_ARMEntryPoint !=
       (((uintptr_t)&unit->mt_ARMCode[0])|EXEC_ALIAS_BIT)) {
        SAY("FAIL: Emu68 exec alias mismatch\n");return 12;
    }
    if(jit_sync_fail) { SAY("FAIL: cache publish rejected\n");return 13; }
    capture_t c={0};
    c.sr=SR_X; /* ADDQ recalculates X, unlike MOVEQ */
    pi5_run_emulated_block(unit->mt_ARMEntryPoint,(uint32_t)SOURCE_ADDR,&c);
    if(c.d0!=expected_d0 || c.d1!=expected_d1 || c.pc!=SOURCE_ADDR+8u || c.insns!=4u) {
        SAY("FAIL: D0/D1/PC/insn count after four 68K opcodes\n");return 14;
    }
    if((c.sr & SR_CCR)!=nzvc) {
        SAY("FAIL: actual Emu68 SR flags, got: ");hex32(c.sr);SAY("expected: ");hex32(nzvc);return 18;
    }
    if(M68K_VerifyUnitCRC32(unit)!=unit) {
        SAY("FAIL: unchanged block CRC verification\n");return 15;
    }
    return 0;
}
/* Execute a real 68K BRA across a translation-unit boundary, keeping D/SR.
 * Also verify the original Emu68 JIT cache rejects changed JIT_CONTROL.
 */
static int branch_exit_test(void) {
    uint16_t *src=source();
    src[0]=0x7005; /* MOVEQ #5,D0 */
    src[1]=0x6002; /* BRA.s +2, skip the next 68K instruction */
    src[2]=0x727f; /* MOVEQ #127,D1, must be skipped */
    src[3]=0x7209; /* MOVEQ #9,D1 */
    src[4]=0x5280; /* ADDQ.L #1,D0 */
    src[5]=0x7200; /* 68K opcode buffer guard */

    /* Changing translation depth invalidates the previous 4-opcode unit. */
    state.JIT_CONTROL=(2u<<JCCB_INSN_DEPTH);
    extern struct List LRU;
    struct M68KTranslationUnit *old=(struct M68KTranslationUnit*)
        ((char*)LRU.lh_Head.ln_Next -
         __builtin_offsetof(struct M68KTranslationUnit,mt_LRUNode));
    if (M68K_VerifyUnit(old)!=NULL) {
        SAY("FAIL: JIT configuration change did not invalidate old unit\n");
        return 22;
    }

    struct M68KTranslationUnit *u0=M68K_GetTranslationUnit(src);
    if(!u0 || u0->mt_M68kInsnCnt!=2u) {
        SAY("FAIL: incorrect first branch translation count\n");return 23;
    }
    capture_t c={0};
    c.sr=SR_X;
    pi5_run_emulated_block(u0->mt_ARMEntryPoint,(uint32_t)SOURCE_ADDR,&c);
    if(c.d0!=5u || c.d1!=0u || c.pc!=SOURCE_ADDR+6u || c.insns!=2u) {
        SAY("FAIL: 68K BRA did not skip middle MOVEQ and exit at target\n");
        SAY("branch PC=");hex32(c.pc);
        SAY("D0=");hex32(c.d0);SAY("D1=");hex32(c.d1);
        return 24;
    }

    struct M68KTranslationUnit *u1=M68K_GetTranslationUnit(src+3);
    if(!u1 || u1->mt_M68kInsnCnt!=2u) {
        SAY("FAIL: failed to translate second branch target block\n");return 25;
    }
    pi5_run_emulated_block(u1->mt_ARMEntryPoint,c.pc,&c);
    if(c.d0!=6u || c.d1!=9u || c.pc!=SOURCE_ADDR+10u || c.insns!=4u) {
        SAY("FAIL: failed to resume D0/D1/SR/PC at branch target\n");
        SAY("branch PC=");hex32(c.pc);
        SAY("D0=");hex32(c.d0);SAY("D1=");hex32(c.d1);
        return 26;
    }
    if(M68K_VerifyUnitCRC32(u0)!=u0 ||
       M68K_VerifyUnitCRC32(u1)!=u1) {
        SAY("FAIL: checksum failed for immutable branch blocks\n");return 27;
    }
    SAY("PASS: BRA exits first translation, skips opcode and resumes second block\n");

    /* Change the BRANCH DISPLACEMENT, not just a MOVEQ immediate. The old
     * translation must be discarded before it can run with a stale target.
     */
    src[1]=0x6004; /* BRA.s +4 -> PC+8 (skip both D1 MOVEs) */
    if(M68K_VerifyUnitCRC32(u0)!=NULL) {
        SAY("FAIL: changed BRA displacement retained stale JIT block\n");return 28;
    }
    struct M68KTranslationUnit *u2=M68K_GetTranslationUnit(src);
    if(!u2 || u2->mt_M68kInsnCnt!=2u) {
        SAY("FAIL: changed BRA did not retranslate\n");return 29;
    }
    capture_t d={0};
    pi5_run_emulated_block(u2->mt_ARMEntryPoint,(uint32_t)SOURCE_ADDR,&d);
    if(d.d0!=5u || d.pc!=SOURCE_ADDR+8u || d.insns!=2u) {
        SAY("FAIL: stale branch target after mutation\n");return 30;
    }
    SAY("PASS: changed BRA displacement invalidated and retranslated target\n");
    return 0;
}

int pi5_full_unit_main(void) {
    int st=initialize();if(st) return st;
    uint16_t *src=source();
    src[0]=0x7005; /* MOVEQ #5,D0 */
    src[1]=0x7207; /* MOVEQ #7,D1 */
    src[2]=0x5280; /* ADDQ.L #1,D0 */
    src[3]=0x7209; /* MOVEQ #9,D1 */
    st=expect_block(6,9,0);
    if(st) return st;
    SAY("PASS: Emu68 four-opcode block: D0=6 D1=9 PC advanced 8\n");
    src[0]=0x700a; /* mutate original source while translations remain cached */
    /* The saved block can be found in LRU list; use the last returned entry. */
    extern struct List LRU;
    struct M68KTranslationUnit *old=(struct M68KTranslationUnit*)
        ((char*)LRU.lh_Head.ln_Next - __builtin_offsetof(struct M68KTranslationUnit,mt_LRUNode));
    if(!old || M68K_VerifyUnitCRC32(old)!=NULL || jit_freed==0u) {
        SAY("FAIL: changed source not invalidated\n");return 16;
    }
    st=expect_block(11,9,0);
    if(st) return st;
    SAY("PASS: JIT source mutation invalidated CRC and retranslated D0=11\n");

    /* Distinct NZVC results from real 68K MOVEQ flag generation. */
    src[3]=0x7200; /* MOVEQ #0,D1 sets Z */
    old=(struct M68KTranslationUnit*)
        ((char*)LRU.lh_Head.ln_Next -
         __builtin_offsetof(struct M68KTranslationUnit,mt_LRUNode));
    if(M68K_VerifyUnitCRC32(old)!=NULL) {
        SAY("FAIL: zero result source change ignored\n");return 19;
    }
    st=expect_block(11,0,SR_Z);
    if(st) return st;
    SAY("PASS: MOVEQ zero sets Z; ADDQ previously cleared X\n");

    src[3]=0x72ff; /* MOVEQ #-1,D1 sets N */
    old=(struct M68KTranslationUnit*)
        ((char*)LRU.lh_Head.ln_Next -
         __builtin_offsetof(struct M68KTranslationUnit,mt_LRUNode));
    if(M68K_VerifyUnitCRC32(old)!=NULL) {
        SAY("FAIL: negative result source change ignored\n");return 20;
    }
    st=expect_block(11,0xffffffffu,SR_N);
    if(st) return st;
    SAY("PASS: MOVEQ negative sets N; ADDQ previously cleared X\n");

    /* With only MOVEQ instructions, X from the starting SR must survive. */
    src[2]=0x7401; /* MOVEQ #1,D2, replacing ADDQ.L */
    src[3]=0x7200; /* MOVEQ #0,D1 sets Z without changing X */
    old=(struct M68KTranslationUnit*)
        ((char*)LRU.lh_Head.ln_Next -
         __builtin_offsetof(struct M68KTranslationUnit,mt_LRUNode));
    if(M68K_VerifyUnitCRC32(old)!=NULL) {
        SAY("FAIL: opcode replacement source change ignored\n");return 21;
    }
    st=expect_block(10,0,SR_X|SR_Z);
    if(st) return st;
    SAY("PASS: MOVEQ-only block preserves X and updates Z\n");

    st=branch_exit_test();
    if(st) return st;

    extern volatile uint32_t unsupported_test_calls;
    if (unsupported_test_calls) {
        SAY("FAIL: unexpected test-only runtime stub was reached\n");return 17;
    }
    return 0;
}
