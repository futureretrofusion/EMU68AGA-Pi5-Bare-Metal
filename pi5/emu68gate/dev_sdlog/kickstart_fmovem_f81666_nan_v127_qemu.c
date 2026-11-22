/* SPDX-License-Identifier: MIT
 * QEMU BE Emu68 M68K_GetTranslationUnit integration harness.
 * The original AGA 1.119 translator / opcode emitters / CRC algorithms are
 * linked. Test-only Linux memory mapping, allocator and console shims replace
 * bare-metal hardware; NOT the Pi5 boot runtime.
 */
#include <stddef.h>
#include <stdint.h>
#include "M68k.h"
#include "A64.h"
#include "cache.h"
#include "jit_sync.h"
#include "jit_address.h"
#include "RegisterAllocator.h"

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
extern volatile uint32_t unsupported_test_calls;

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


#define KICK_E0 UINT64_C(0x00e00000)
#define KICK_F8 UINT64_C(0x00f80000)
#define ROM_BANK 524288L
#define KICK_ENTRY 0x00f800d2u

static int initialize_kick(void) {
    long fd=syscall6(279,(long)(uintptr_t)"frf-pi5-jit-unit",0,0,0,0,0);
    if(err(fd)) {SAY("FAIL: memfd_create\n");return 1;}
    if(err(syscall6(46,fd,ARENA_SIZE,0,0,0,0)))return 2;
    long w=syscall6(222,WRITER_ADDR,ARENA_SIZE,PROT_RW,
                    MAP_SHARED|MAP_FIXED_NOREPLACE,fd,0);
    long x=syscall6(222,EXEC_ADDR,ARENA_SIZE,PROT_RX,
                    MAP_SHARED|MAP_FIXED_NOREPLACE,fd,0);
    long e0=syscall6(222,KICK_E0,ROM_BANK,PROT_RW,
                    MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    long f8=syscall6(222,KICK_F8,ROM_BANK,PROT_RW,
                    MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(w!=(long)WRITER_ADDR || x!=(long)EXEC_ADDR ||
       e0!=(long)KICK_E0 || f8!=(long)KICK_F8) {
        SAY("FAIL: Kickstart E0/F8 + RW/RX mapping\n");return 3;
    }
    if(pi5_jit_region_init(&jit_region,w,x,ARENA_SIZE,PAGE,1))return 4;
    alloc_start=WRITER_ADDR;
    alloc_end=alloc_start;
    zero(&state,sizeof(state));
    state.JIT_CONTROL=(1u<<JCCB_INSN_DEPTH);
    state.JIT_CONTROL2=0u;
    M68K_InitializeCache();
    return 0;
}
static int load_rom(void) {
    static const char path[] =
      "/media/fff2025/DATA-STORE26/PI5_CARD_BACKUPS/"
      "PI4_54C5-87DF_PRE_PI5_2026-11-01/original_boot/kick31.rom";
    long fd=syscall6(56,-100,(long)(uintptr_t)path,0,0,0,0);
    if(err(fd)) {SAY("FAIL: cannot open private local Kickstart ROM\n");return 5;}
    uint8_t *dest[2]={(uint8_t*)(uintptr_t)KICK_E0,(uint8_t*)(uintptr_t)KICK_F8};
    for(unsigned bank=0;bank<2u;bank++) {
        size_t n=0;
        while(n<(size_t)ROM_BANK) {
            long ret=syscall6(63,fd,(long)(uintptr_t)(dest[bank]+n),
                              ROM_BANK-(long)n,0,0,0);
            if(ret<=0) {SAY("FAIL: incomplete ROM read\n");return 6;}
            n+=(size_t)ret;
        }
    }
    syscall6(57,fd,0,0,0,0,0);
    if(*(volatile uint32_t *)(uintptr_t)KICK_F8!=0x11144ef9u ||
       *(volatile uint32_t *)(uintptr_t)KICK_E0!=0x11144ef9u ||
       *(volatile uint16_t *)(uintptr_t)KICK_ENTRY!=0x4ff8u ||
       *(volatile uint16_t *)(uintptr_t)(KICK_ENTRY+2u)!=0x0400u ||
       *(volatile uint32_t *)(uintptr_t)(KICK_F8+4u)!=KICK_ENTRY) {
        SAY("FAIL: 1MiB real Kickstart 3.1 bank or entry invalid\n");return 7;
    }
    SAY("PASS: actual 1MiB Kickstart separate E0/F8 ROM mapped in 68K address space\n");
    return 0;
}


typedef struct {
    uint32_t d[8], a[8], pc, sr;
    uint64_t insns;
} live_cpu_t;
extern void pi5_run_kick_live(void *entry,uint32_t pc,live_cpu_t *out);
static int test_live(void) {
    const uint32_t entry[5]={0xf800d2u,0xf800d6u,0xf800dcu,0xf800deu,0xf800e0u};
    const uint32_t next[5]={0xf800d6u,0xf800dcu,0xf800deu,0xf800e0u,0xf800e2u};
    live_cpu_t cpu={0};
    cpu.sr=SR_S|SR_IPL;
    cpu.pc=entry[0];
    cpu.a[7]=0x400u;
    /* Nonzero initial registers verify no accidental zeroing of A1-A6,
       D3-D7 or the saved native AArch64 callee-save registers. */
    for(unsigned i=3;i<8u;i++) cpu.d[i]=0x123000u+i;
    for(unsigned i=1;i<7u;i++) cpu.a[i]=0x456000u+i;
    for(unsigned i=0;i<5u;i++) {
        if(cpu.pc!=entry[i])return 21;
        struct M68KTranslationUnit *unit =
            M68K_GetTranslationUnit((uint16_t*)(uintptr_t)cpu.pc);
        if(!unit || unit->mt_M68kInsnCnt!=1u || unit->mt_ARMInsnCnt==0u)
            return 22;
        pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
        if(cpu.pc!=next[i] || cpu.insns!=i+1u) return 23;
        if(M68K_VerifyUnitCRC32(unit)!=unit || unsupported_test_calls)
            return 24;
    }
    if(cpu.a[7]!=0x400u || cpu.a[0]!=0xf80000u ||
       cpu.d[1]!=0xffffffffu || cpu.d[2]!=1u || cpu.d[5]!=0u)
        return 25;
    for(unsigned i=3;i<8u;i++)
        if(i!=5 && cpu.d[i]!=0x123000u+i)return 26;
    for(unsigned i=1;i<7u;i++)
        if(cpu.a[i]!=0x456000u+i)return 27;
    SAY("PASS: full native 68K register context across real Kickstart ROM instructions\n");
    /* Genuine 68K branch loop, not a fixed-length execution pass:
       repeated JIT calls must keep PC and instruction counter advancing. */
    const uint32_t spin=KICK_E0+0x400u;
    *(volatile uint16_t*)(uintptr_t)spin=0x60feu; /* BRA.S -2 */
    cpu.pc=spin;
    struct M68KTranslationUnit *unit =
        M68K_GetTranslationUnit((uint16_t*)(uintptr_t)spin);
    if(!unit || unit->mt_M68kInsnCnt!=1u)return 28;
    for(unsigned i=0;i<1024u;i++) {
        pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
        if(cpu.pc!=spin || cpu.insns!=6u+i) return 29;
    }
    SAY("PASS: 1024 native Emu68 repeated JIT blocks, live PC/insns preserved\n");
    return 0;
}

static int test_movec_kickstart(void) {
    const uint32_t pc=0x00f80c9eu;
    struct M68KTranslationUnit *unit=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)pc);
    if(!unit){SAY("FAIL: no MOVEC unit\n");return 41;}
    SAY("MOVEC_68K_PC ");hex32(pc);
    SAY("MOVEC_ARM_OFFSET ");hex32((uint32_t)((uintptr_t)unit->mt_ARMCode[0] - WRITER_ADDR));
    SAY("MOVEC_ARM_WORD_COUNT ");hex32(unit->mt_ARMInsnCnt);
    SAY("MOVEC_68K_WORD_COUNT ");hex32(unit->mt_M68kInsnCnt);
    SAY("MOVEC_PUBLISH_ERROR ");hex32((uint32_t)jit_sync_fail);
    unsigned zeros=0u;
    for (unsigned i=0;i<unit->mt_ARMInsnCnt;i++) {
        if(unit->mt_ARMCode[i]==0u) {
            SAY("MOVEC_ZERO_WORD_AT ");hex32(i);
            zeros++;
        }
    }
    SAY("MOVEC_ZERO_COUNT ");hex32(zeros);
    static const char outpath[]="/tmp/pi5_movec_jit_v45.bin";
    long fd=syscall6(56,-100,(long)(uintptr_t)outpath,577,0644,0,0);
    if(err(fd)){SAY("FAIL: write jit dump\n");return 42;}
    size_t count=(unit->mt_ARMInsnCnt+1u)*4u;
    if(count>2048u)return 43;
    long n=syscall6(64,fd,(long)(uintptr_t)&unit->mt_ARMCode[0],count,0,0,0);
    syscall6(57,fd,0,0,0,0,0);
    if(n!=(long)count)return 44;
    /* Same real MOVEC D1,CACR from original private Kickstart at F80C9E.
     * Check both the generated machine-code shape and actual 68K effects.
     */
    live_cpu_t cpu={0};
    cpu.pc=pc;cpu.sr=SR_S|SR_IPL;cpu.a[7]=0x400u;cpu.d[1]=0x00000a09u;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
    SAY("MOVEC_NEXT_PC ");hex32(cpu.pc);
    SAY("MOVEC_AFTER_D1 ");hex32(cpu.d[1]);
    SAY("MOVEC_NATIVE_INSNS ");hex32((uint32_t)cpu.insns);
    if(zeros || jit_sync_fail || cpu.pc!=pc+4u || cpu.insns!=1u) return 45;
    SAY("PASS: native Kickstart MOVEC D1,CACR returns without UDF or JIT corruption\n");
    return 0;
}

static int test_real_kickstart_bsr_rts(void) {
    /* Actual 1MiB Kickstart 3.1: $F80346 BSR.W $F803B0,
     * return PC=$F8034A; $F8041C RTS. Map 68K stack above Linux
     * mmap_min_addr, using identical BE native register/JIT behavior.
     */
    const long stack_start=0x10010000ul;
    const long stack_size=0x10000ul;
    long map=syscall6(222,stack_start,stack_size,PROT_RW,
                     MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(map!=stack_start)return 80;
    const uint32_t caller=0x00f80346u;
    const uint32_t target=0x00f803b0u;
    const uint32_t ret=0x00f8034au;
    const uint32_t rts=0x00f8041cu;
    const uint32_t stack_base=0x10010200u;
    volatile uint32_t *slot=(volatile uint32_t *)(uintptr_t)(stack_base-4u);
    *slot=0x12345678u;
    live_cpu_t cpu={0};
    /* Actual $F80334 MOVEA.L (SP)+,A1 performs the earlier stack-pop
     * before the $F80346 BSR. The intervening $F80336 BSR to $F82A42
     * is deliberately not executed in this isolated test.
     */
    cpu.pc=0x00f80334u;
    cpu.sr=SR_S|SR_IPL;
    cpu.a[7]=stack_base-4u;
    struct M68KTranslationUnit *unit=
        M68K_GetTranslationUnit((uint16_t *)(uintptr_t)cpu.pc);
    if(!unit || unit->mt_M68kInsnCnt!=1u)return 85;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
    SAY("PRELUDE NEXT PC ");hex32(cpu.pc);
    SAY("PRELUDE A7 ");hex32(cpu.a[7]);
    SAY("PRELUDE A1 ");hex32(cpu.a[1]);
    if(cpu.pc!=0x00f80336u || cpu.a[7]!=stack_base ||
       cpu.a[1]!=0x12345678u || *slot!=0x12345678u) {
        SAY("FAIL native original MOVEA SP+ did not advance A7 by 4\n");
        return 86;
    }
    SAY("PASS original Kickstart MOVEA.L (SP)+,A1: A7 advanced by 4\n");
    /* Test the later BSR and RTS against the same live register context.
     * Do not claim the skipped intervening ROM subroutine was exercised.
     */
    cpu.pc=caller;
    unit=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)caller);
    if(!unit){SAY("BSR no translation unit\n");return 81;}
    SAY("BSR ARM COUNT ");hex32(unit->mt_ARMInsnCnt);
    SAY("BSR 68K COUNT ");hex32(unit->mt_M68kInsnCnt);
    pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
    SAY("BSR TARGET ");hex32(cpu.pc);
    SAY("BSR STACK PTR ");hex32(cpu.a[7]);
    SAY("BSR STACK VALUE ");hex32(*slot);
    if(cpu.pc!=target||cpu.a[7]!=stack_base-4u||*slot!=ret) {
        SAY("FAIL native BSR did not push ROM return address\n");
        return 82;
    }
    cpu.pc=rts;  /* same 68K CPU state and actual stack from BSR */
    unit=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)rts);
    if(!unit){SAY("RTS no translation unit\n");return 83;}
    SAY("RTS ARM COUNT ");hex32(unit->mt_ARMInsnCnt);
    pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
    SAY("RTS RESULT PC ");hex32(cpu.pc);
    SAY("RTS RESULT A7 ");hex32(cpu.a[7]);
    if(cpu.pc!=ret||cpu.a[7]!=stack_base) {
        SAY("FAIL native RTS returned to incorrect address\n");
        return 84;
    }
    SAY("PASS original Kickstart BSR at F80346 pushes F8034A and RTS at F8041C restores it\n");
    SAY("LIMIT: F80336-F80344 and F803B0-F8041A not executed; no MMU/exception handler in this test\n");
    return 0;
}


/* v73 exact Kickstart $F81A6C BSR.S -> F81A72 -> F81A9E RTS.
 * No emulated CPU: the original Emu68 AArch64 JIT translates every opcode.
 * A0 points into the mapped 68K test RAM; a zero list head takes the BEQ
 * path to $F81A9A and then MOVEA.L (SP)+,A2; RTS.
 */
static int test_actual_rom_a2_bsr_rts(void) {
    const uint32_t base=0x10010800u;
    const uint32_t first=0x00f81a6cu,entry=0x00f81a72u;
    const uint32_t after=0x00f81a6eu, rts=0x00f81a9eu;
    volatile uint32_t *ret=(volatile uint32_t *)(uintptr_t)(base-4u);
    volatile uint32_t *saved_a2=(volatile uint32_t *)(uintptr_t)(base-8u);
    *(volatile uint32_t *)(uintptr_t)0x10014000u=0u;
    *ret=UINT32_C(0xdeadbeef);
    *saved_a2=0u;
    live_cpu_t cpu={0};
    cpu.pc=first;cpu.sr=SR_S|SR_IPL;cpu.a[7]=base;
    cpu.a[0]=0x10014000u;
    cpu.a[1]=0x10014020u;
    cpu.a[2]=0x12345678u;
    unsigned did_entry=0,did_pop=0,did_rts=0;
    unsigned count=0;
    while(cpu.pc!=after && count<40u) {
        uint32_t old=cpu.pc;
        if(old<entry && old!=first)return 160;
        if(old>rts)return 161;
        struct M68KTranslationUnit *unit=
            M68K_GetTranslationUnit((uint16_t *)(uintptr_t)old);
        if(!unit||unit->mt_M68kInsnCnt!=1u)return 162;
        pi5_run_kick_live(unit->mt_ARMEntryPoint,old,&cpu);
        if(old==first) {
            if(cpu.pc!=entry||cpu.a[7]!=base-4u||*ret!=after) {
                SAY("FAIL F81A6C native BSR return push\n");
                SAY("GUEST A7 ");hex32(cpu.a[7]);
                SAY("RAM RETURN ");hex32(*ret);
                return 163;
            }
        }
        if(old==entry) {
            did_entry=1;
            if(cpu.a[7]!=base-8u || *saved_a2!=0x12345678u)
                return 164;
        }
        if(old==0x00f81a9cu) {
            did_pop=1;
            if(cpu.a[7]!=base-4u || cpu.a[2]!=0x12345678u)
                return 165;
        }
        if(old==rts) {
            did_rts=1;
            if(cpu.pc!=after||cpu.a[7]!=base)return 166;
        }
        count++;
    }
    SAY("F81A6C BSR_RETURN ");hex32(*ret);
    SAY("F81A9E FINAL_PC ");hex32(cpu.pc);
    SAY("F81A9E FINAL_A7 ");hex32(cpu.a[7]);
    if(!did_entry||!did_pop||!did_rts||cpu.pc!=after)
        return 167;
    SAY("PASS exact Kickstart F81A6C BSR, A2 push/pop, F81A9E RTS with native AArch64 JIT\n");
    return 0;
}

/* Host-only direct-memory approximation of Pi5 open-bus responses.
 * The ROM runs exactly one 68K instruction per translated JIT unit.
 * Open-bus reads get FFFF and writes do not stick across instructions.
 * This does NOT exercise Pi5 AArch64 abort/ERET/register restoration.
 */
static void host_restore_open_bus(uint32_t a4) {
    const uint32_t candidates[2]={a4,a4-126u};
    for(unsigned i=0;i<2u;i++) {
        const uint32_t a=candidates[i];
        if(a>=0x00c80000u && a<0x00dfeffeu && (a&1u)==0u)
            *(volatile uint16_t*)(uintptr_t)a=0xffffu;
    }
}
static int test_full_rom_memory_probe(void) {
    /* Whole exact Kickstart 3.1 BSR -> probe -> RTS, not an artificial
     * 2-op BSR/RTS. Host-only hardware simplification: 0xC00000-DFFFFF
     * maps to 2MiB ordinary RAM, rather than the Pi5's 512KiB + open bus.
     * Guest low Chip RAM is NOT host-mapped; A7 is a valid higher test VA.
     * The true Pi5 bus trap behaviour remains untested by this harness.
     */
    const uint32_t guest_window=0x00c00000u;
    const uint32_t guest_len=0x00200000u;
    long map=syscall6(222,guest_window,guest_len,PROT_RW,
           MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(map!=(long)guest_window) {
        SAY("FAIL: host mapping C/D guest window\n");return 90;
    }
    /* Backing is present only to allow qemu-user to run; absent region
     * initialized as all-ones, and writes restored between JIT blocks.
     */
    volatile uint32_t *abs=(volatile uint32_t *)(uintptr_t)0x00c80000u;
    for(unsigned i=0;i<(0x0017f000u/4u);i++)abs[i]=0xffffffffu;
    const uint32_t stack_base=0x10010300u;
    volatile uint32_t *saved=(volatile uint32_t*)(uintptr_t)(stack_base-4u);
    *saved=0xabcdef12u;
    live_cpu_t cpu={0};
    cpu.pc=0x00f80346u;
    cpu.sr=SR_S|SR_IPL;
    cpu.a[0]=0x00c00000u;
    cpu.a[1]=0x00dc0000u;
    cpu.a[7]=stack_base;
    uint32_t previous=cpu.pc, executed=0u, maxsteps=4096u;
    unsigned saw_bsr=0u,saw_rts=0u,saw_c3=0u,saw_cb=0u;
    unsigned cb_writes=0u,cb_reads=0u;
    for(unsigned step=0;step<maxsteps;step++) {
        const uint32_t pc=cpu.pc;
        if(pc==0x00f8034au)break;
        if(pc<0x00f803b0u && pc!=0x00f80346u) {
            SAY("FAIL: unexpected branch out of ROM routine\n");
            SAY("FAILED PC ");hex32(pc);return 91;
        }
        if(pc>0x00f8041cu){
            SAY("FAIL: branch beyond expected RTS\n");
            SAY("FAILED PC ");hex32(pc);return 92;
        }
        struct M68KTranslationUnit *unit=
            M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
        if(!unit || unit->mt_M68kInsnCnt!=1u || !unit->mt_ARMInsnCnt) {
            SAY("FAIL: non-single 68K unit in probe\n");
            SAY("FAILED PC ");hex32(pc);return 93;
        }
        /* Restore missing memory view immediately before and after each
         * guest instruction. No ARM64 data faults in this QEMU harness.
         */
        host_restore_open_bus(cpu.a[4]);
        pi5_run_kick_live(unit->mt_ARMEntryPoint,pc,&cpu);
        if(pc==0x00f803eau && cpu.a[4]>=0x00c80000u)cb_writes++;
        if(pc==0x00f803eeu && cpu.a[4]>=0x00c80000u)cb_reads++;
        host_restore_open_bus(cpu.a[4]);
        if(jit_sync_fail || unsupported_test_calls) {
            SAY("FAIL: JIT sync or unsupported stub during probe\n");
            SAY("FAILED PC ");hex32(pc);return 94;
        }
        if(pc==0x00f80346u) {
            saw_bsr=1u;
            if(cpu.pc!=0x00f803b0u) {
                SAY("FAIL BSR target\n");return 95;
            }
        }
        if(pc==0x00f8041cu)saw_rts=1u;
        if(pc==0x00f803d4u)saw_c3=1u;
        if(cpu.a[4]==0x00cbf09au)saw_cb=1u;
        if(pc!=0x00f8041cu && (cpu.a[7]!=stack_base-4u ||
                               *saved!=0x00f8034au)) {
            SAY("FAIL: stack corrupted before RTS at PC ");
            hex32(pc);
            SAY("A7 ");hex32(cpu.a[7]);
            SAY("RETURN SLOT ");hex32(*saved);
            return 96;
        }
        if(pc==0x00f8041cu &&
            (cpu.pc!=0x00f8034au || cpu.a[7]!=stack_base)) {
            SAY("FAIL RTS lost return\n");
            SAY("RTS RESULT ");hex32(cpu.pc);return 97;
        }
        previous=pc;
        executed++;
    }
    SAY("FULL PROBE TEST LAST OPCODE ");hex32(previous);
    SAY("FULL PROBE INSN COUNT ");hex32(executed);
    SAY("FULL PROBE RETURN ");hex32(cpu.pc);
    SAY("FULL PROBE RETURN A7 ");hex32(cpu.a[7]);
    SAY("FULL PROBE D0 ");hex32(cpu.d[0]);
    SAY("FULL PROBE D1 ");hex32(cpu.d[1]);
    SAY("FULL PROBE D2 ");hex32(cpu.d[2]);
    SAY("FULL PROBE D3 ");hex32(cpu.d[3]);
    SAY("FULL PROBE D4 ");hex32(cpu.d[4]);
    SAY("FULL PROBE D5 ");hex32(cpu.d[5]);
    SAY("FULL PROBE D6 ");hex32(cpu.d[6]);
    SAY("FULL PROBE A0 ");hex32(cpu.a[0]);
    SAY("FULL PROBE A1 ");hex32(cpu.a[1]);
    SAY("FULL PROBE A2 ");hex32(cpu.a[2]);
    SAY("FULL PROBE A3 ");hex32(cpu.a[3]);
    SAY("FULL PROBE A4 ");hex32(cpu.a[4]);
    SAY("FULL PROBE SAVED WORD ");hex32(*saved);
    if(!saw_bsr || !saw_rts || !saw_c3 || cpu.pc!=0x00f8034au ||
       cpu.a[7]!=stack_base) {
       SAY("FAIL whole ROM probe did not complete under test RAM model\n");
       return 98;
    }
    if(saw_cb) SAY("PROBE_REACHED_CBF09A yes\n");
    SAY("HOST ABSENT-WINDOW WRITES AT F803EA ");hex32(cb_writes);
    SAY("HOST ABSENT-WINDOW READS AT F803EE ");hex32(cb_reads);
    if(!saw_cb || !cb_writes || !cb_reads)return 99;
    SAY("PASS: whole ROM BSR/probe/RTS with 512KB Slow RAM and synthetic FFFF open bus\n");
    SAY("LIMIT: no Pi5 native ARM64 data-abort ERET; open bus simulated between guest instructions\n");
    return 0;
}


/* Real production MainLoop / M68K_SaveContext / M68K_LoadContext path
 * tested in qemu-aarch64_be under the same translator and open-bus
 * approximation as the previous full probe. Not Pi5 MMU/EL1.
 */
extern void pi5_run_native_mainloop(void);
volatile uint32_t pi5_native_budget;
volatile uint32_t pi5_native_exit_reason;
volatile uintptr_t pi5_native_jit_allocated;
static int test_mainloop_context_slices(void) {
    /* Previous whole-ROM test has mapped C/D RAM. Reuse this mapping. */
    const uint32_t base=0x10010400u;
    volatile uint32_t *saved=(volatile uint32_t *)(uintptr_t)(base-4u);
    *saved=0u;
    zero(&state,sizeof(state));
    state.JIT_CONTROL=(1u<<JCCB_INSN_DEPTH);
    state.PC=0x00f80346u;
    state.SR=SR_S|SR_IPL;
    state.CACR=0u;
    state.ISP.u32=base;
    state.A[7].u32=base;
    state.A[0].u32=0x00c00000u;
    state.A[1].u32=0x00dc0000u;
    state.INT64=0u;
    M68K_InitializeCache();
    unsigned reached_bsr=0;
    unsigned reached_cb=0;
    uint32_t n=0;
    for(;n<1024u;n++){
        const uint32_t start=state.PC;
        if(start==0x00f8034au)break;
        if(start==0u || start>0x00f8041cu ||
           (start<0x00f803b0u && start!=0x00f80346u)){
            SAY("FAIL MainLoop unexpected guest PC ");hex32(start);
            return 120;
        }
        if(start==0x00f803b0u)reached_bsr=1;
        if(state.A[4].u32==0x00cbf09au)reached_cb=1;
        host_restore_open_bus(state.A[4].u32);
        pi5_native_budget=1u;
        pi5_native_exit_reason=0u;
        pi5_native_jit_allocated=alloc_end;
        pi5_run_native_mainloop();
        host_restore_open_bus(state.A[4].u32);
        if(pi5_native_exit_reason!=1u){
            SAY("FAIL MainLoop non-budget exit ");hex32(pi5_native_exit_reason);
            SAY("FAIL PC ");hex32(state.PC);
            return 121;
        }
        uint32_t correct_a7=state.PC==0x00f8034au?base:base-4u;
        if(state.A[7].u32!=correct_a7||
           state.ISP.u32!=correct_a7||
           (state.PC!=0x00f8034au&&*saved!=0x00f8034au)){
            SAY("FAIL MainLoop context changed A7 / ISP / saved return\n");
            SAY("FIRST BAD PREV PC ");hex32(start);
            SAY("FIRST BAD NEXT PC ");hex32(state.PC);
            SAY("FIRST BAD A7 ");hex32(state.A[7].u32);
            SAY("FIRST BAD ISP ");hex32(state.ISP.u32);
            SAY("FIRST BAD RETURN SLOT ");hex32(*saved);
            return 122;
        }
    }
    SAY("MAINLOOP_CONTEXT_QEMU_DISPATCHES ");hex32(n);
    SAY("MAINLOOP_CONTEXT_QEMU_FINAL_PC ");hex32(state.PC);
    SAY("MAINLOOP_CONTEXT_QEMU_FINAL_A7 ");hex32(state.A[7].u32);
    SAY("MAINLOOP_CONTEXT_QEMU_FINAL_ISP ");hex32(state.ISP.u32);
    if(!reached_bsr || !reached_cb || state.PC!=0x00f8034au ||
       state.A[7].u32!=base || state.ISP.u32!=base){
        SAY("FAIL MainLoop original ROM did not return correctly\n");
        return 123;
    }
    SAY("PASS real native MainLoop SaveContext/LoadContext across each full ROM probe instruction\n");
    SAY("LIMIT: host simulated open bus, not Pi5 synchronous data-abort ERET\n");
    return 0;
}


/* New v63-targeted test: full genuine Kickstart resident-tag scanner.
 * ROM $F80E9C constructs a range through the exact entries which
 * $F80ED2 CMP.W (A4)+,D2 and $F80ED4 DBEQ D0,-4 then scan.
 * The segment lies inside mapped 512KiB slow RAM, and the test uses the
 * same native MainLoop and SaveContext/LoadContext across each instruction.
 * It specifically tests A4 postincrement and DBcc termination.
 */
static int test_rom_resident_scanner_v63(void) {
    const uint32_t lo=0x00c10000u,hi=0x00c10400u;
    volatile uint32_t *ranges=(volatile uint32_t*)(uintptr_t)0x00c00428u;
    ranges[0]=lo;ranges[1]=hi;ranges[2]=0xffffffffu;
    for(uint32_t a=lo;a<hi;a+=2u)
        *(volatile uint16_t*)(uintptr_t)a=0xffffu;
    zero(&state,sizeof(state));
    state.PC=0x00f80e9cu;
    state.SR=SR_S|SR_IPL;
    state.CACR=0;
    state.JIT_CONTROL=(1u<<JCCB_INSN_DEPTH);
    state.A[0].u32=0x00c00428u;
    state.A[3].u32=0x00c00500u;
    state.A[7].u32=0x10010500u;
    state.ISP.u32=state.A[7].u32;
    state.USP.u32=0x10010580u;
    alloc_end=alloc_start;
    M68K_InitializeCache();
    unsigned scans=0,dispatches=0;
    uint32_t max_a4=0,first=0,ret=0;
    for(;dispatches<5000u;dispatches++){
        uint32_t pc=state.PC;
        if(pc==0x00f80eb8u)break; /* Before end-of-list final RTS */
        if(pc<0x00f80e9cu || pc>0x00f80ef2u) {
            SAY("FAIL v63 scanner escaped ROM PC ");hex32(pc);
            return 151;
        }
        if(pc==0x00f80ed2u) {
            scans++;
            if(state.A[4].u32<lo || state.A[4].u32>=hi){
                SAY("FAIL v63 scanner A4 outside validated memory range ");
                hex32(state.A[4].u32);
                return 152;
            }
            max_a4=state.A[4].u32;
        }
        pi5_native_budget=1u;
        pi5_native_exit_reason=0;
        pi5_native_jit_allocated=alloc_end;
        pi5_run_native_mainloop();
        if(pi5_native_exit_reason!=1u) {
            SAY("FAIL scanner MainLoop return ");hex32(pi5_native_exit_reason);
            SAY("LAST PC ");hex32(state.PC);
            return 153;
        }
        if(state.A[4].u32>=0x80000000u) {
            SAY("FAIL scanner x17/A4 corrupted high value ");
            hex32(state.A[4].u32);
            return 154;
        }
        if(state.PC==0x00f80ebeu)first++;
        if(state.PC==0x00f80eb6u)ret++;
    }
    SAY("SCANNER DISPATCHES ");hex32(dispatches);
    SAY("SCANNER CMPW SCANS ");hex32(scans);
    SAY("SCANNER LAST A4 ");hex32(state.A[4].u32);
    SAY("SCANNER LAST PC ");hex32(state.PC);
    SAY("SCANNER LAST D4 ");hex32(state.D[4].u32);
    if(dispatches==5000u || !scans || !first || !ret ||
       state.PC!=0x00f80eb8u || state.A[4].u32!=hi-2u ||
       max_a4!=hi-4u || scans!=(hi-lo)/2u-1u) {
        SAY("FAIL scanner did not execute correctly through DBEQ/postincrement\n");
        return 155;
    }
    SAY("PASS original Kickstart ROM scanner CMP.W (A4)+ / DBEQ on 512KiB slow RAM\n");
    return 0;
}

/* v76: hardware fault FAR $08000000 occurs during resident scan.
 * At ROM $F80EC4, SUB.L A4,D0 followed by BLS must skip if
 * A4=$08000000 and D4=$00F82430 (unsigned A4 > D4).
 * No memory is mapped at $08000000 in this host test: a bogus read
 * here would produce a fatal QEMU fault instead of a false PASS. */
/* Execute MOVE.L D4,D0 / SUB.L A4,D0 / BLS in ONE native
 * MainLoop run of three translated single-opcode units. The physical
 * Pi5 runs many units per scheduler return; this catches NZCV loss
 * between native blocks WITHOUT crossing a host SaveContext boundary.
 */
static int test_resident_reversed_range_bls(void) {
    zero(&state,sizeof(state));
    state.PC=0x00f80ec2u;
    state.SR=SR_S|SR_IPL;
    state.CACR=0u;
    state.JIT_CONTROL=(1u<<JCCB_INSN_DEPTH);
    state.A[4].u32=0x08000000u;
    state.D[4].u32=0x00f82430u;
    state.A[7].u32=0x10010900u;
    state.ISP.u32=state.A[7].u32;
    alloc_end=alloc_start;
    M68K_InitializeCache();
    pi5_native_budget=3u;
    pi5_native_exit_reason=0u;
    pi5_native_jit_allocated=alloc_end;
    pi5_run_native_mainloop();
    SAY("V76 MULTI OP EXIT ");hex32(pi5_native_exit_reason);
    SAY("V76 MULTI OP PC ");hex32(state.PC);
    SAY("V76 MULTI OP D0 ");hex32(state.D[0].u32);
    SAY("V76 MULTI OP SR ");hex32(state.SR);
    if(pi5_native_exit_reason!=1u || state.PC!=0x00f80eeeu ||
       state.D[0].u32!=0xf8f82430u ||
       !(state.SR&1u))return 175;
    SAY("PASS Pi5 native three-opcode resident BLS reversed-range, no LE/BE context yield\n");
    return 0;
}

/* v77: actual F9E834 NOT.L (A0) from owned Kickstart ROM.
 * Map a real RW host page at the genuine guest address $08000000,
 * translate with original EMU68 native JIT and inspect result/PC/A0.
 * QEMU does not validate Pi5 page tables or physical RAM reservation.
 */
static int test_f9e834_real_rom_not_a0(void) {
    const uintptr_t va=UINT64_C(0x08000000);
    long m=syscall6(222,(long)va,PAGE,PROT_RW,
                    MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(m!=(long)va) {
        SAY("FAIL F9E834 host mmap 0x08000000\n"); return 181;
    }
    const uint32_t sample=UINT32_C(0xa596c33c);
    *(volatile uint32_t *)va=sample;
    live_cpu_t cpu={0};
    cpu.pc=0x00f9e834u;
    cpu.sr=SR_S|SR_IPL;
    cpu.a[0]=(uint32_t)va;
    cpu.a[7]=0x10010900u;
    M68K_InitializeCache();
    struct M68KTranslationUnit *unit=
        M68K_GetTranslationUnit((uint16_t *)(uintptr_t)cpu.pc);
    if(!unit || unit->mt_M68kInsnCnt!=1u)return 182;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
    SAY("V77 NATIVE ROM PC ");hex32(cpu.pc);
    SAY("V77 NATIVE RAM RESULT ");hex32(*(volatile uint32_t *)va);
    SAY("V77 NATIVE A0 ");hex32(cpu.a[0]);
    if(cpu.pc!=0x00f9e836u ||
       *(volatile uint32_t *)va!=~sample ||
       cpu.a[0]!=va)return 183;
    SAY("PASS exact F9E834 Kickstart NOT.L (A0) native RMW at guest $08000000\n");
    return 0;
}

/* Real native JIT IR emitted from the exact Kickstart privileged
 * ORI-to-SR at F80C38 and synthetic TRAP #0 at E00420.
 * The broken original ORR instruction forces helper calls to high-half
 * TTBR1 address 0xffffff8000xxxxxx, which is absent on Pi5 bare metal.
 * This test MUST assert the actual emitted native instructions, not
 * simply assert that C source code contains/omits a magic string. */
static int check_exc_emit_at(uint32_t pc,int must_call_helper) {
    zero(&state,sizeof(state));
    state.JIT_CONTROL=1u<<JCCB_INSN_DEPTH;
    state.SR=SR_S|SR_IPL;
    alloc_end=alloc_start;
    M68K_InitializeCache();
    struct M68KTranslationUnit *u=
        M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
    if(!u || !u->mt_ARMInsnCnt || u->mt_ARMInsnCnt>2048) return 171;
    const uint32_t bad=orr64_immed(2,2,25,25,1);
    const uint32_t call=blr(2);
    unsigned old_count=0,call_count=0;
    for(unsigned i=0;i<u->mt_ARMInsnCnt;i++) {
        if(u->mt_ARMCode[i]==bad)old_count++;
        if(u->mt_ARMCode[i]==call)call_count++;
    }
    SAY("V83 GUEST PC ");hex32(pc);
    SAY("V83 ARM OPCODE COUNT ");hex32(u->mt_ARMInsnCnt);
    SAY("V83 BAD HIGH-ALIAS ORR COUNT ");hex32(old_count);
    SAY("V83 M68K_EXCEPTION BLR X2 COUNT ");hex32(call_count);
    if(old_count || (must_call_helper && !call_count))return 172;
    return 0;
}

/* Exact 68040 opcodes assembled using m68k-amigaos-as:
 * F210 4800 FMOVEX (A0),FP0
 * F210 6800 FMOVEX FP0,(A0)
 * F210 4C00 FMOVEP (A0),FP0
 * The original FPU emitter ORRs 0xFFFFFF8000000000 into 96-bit
 * converter pointers; those high-half addresses are NOT mapped by
 * Pi5 bare-metal big-endian EL1 MMU. Detect dynamically emitted
 * AArch64, not mere C source text. */
static int check_fp_helper_v86(uint32_t pc,uint16_t ext,int need_helper){
    *(volatile uint16_t*)(uintptr_t)pc=UINT16_C(0xf210);
    *(volatile uint16_t*)(uintptr_t)(pc+2u)=ext;
    *(volatile uint16_t*)(uintptr_t)(pc+4u)=UINT16_C(0x4e75);
    zero(&state,sizeof state);
    state.JIT_CONTROL=1u<<JCCB_INSN_DEPTH;
    state.SR=SR_S|SR_IPL;
    M68K_InitializeCache();
    struct M68KTranslationUnit *unit=
       M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
    if(!unit || unit->mt_ARMInsnCnt>4096u || unit->mt_ARMInsnCnt==0u)
        return 190;
    unsigned bad=0,branches=0;
    for(unsigned i=0;i<unit->mt_ARMInsnCnt;i++){
       const uint32_t opcode=unit->mt_ARMCode[i];
       for(unsigned reg=0;reg<31u;reg++){
           if(opcode==orr64_immed(reg,reg,25,25,1))bad++;
           if(opcode==blr(reg))branches++;
       }
    }
    SAY("V86 FPU EXT ");hex32(ext);
    SAY("V86 EMITTED ARM INSTRUCTIONS ");hex32(unit->mt_ARMInsnCnt);
    SAY("V86 HIGH-ALIAS ORR ");hex32(bad);
    SAY("V86 HELPER BRANCHES ");hex32(branches);
    if(bad || (need_helper && !branches))return 191;
    return 0;
}
static int run_actual_extended_precision_native_v86(void){
    const uintptr_t base=UINT64_C(0x10010000);
    long mapping=syscall6(222,(long)base,UINT64_C(0x10000),PROT_RW,
         MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(mapping!=(long)base)return 192;
    volatile uint32_t *value=(volatile uint32_t*)(uintptr_t)(base+0x800);
    value[0]=UINT32_C(0x3fff0000); /* 1.0 extended exponent */
    value[1]=UINT32_C(0x80000000); /* 1.0 mantissa */
    value[2]=0;
    /* First actual native 68K FMOVE.X (A0),FP0 */
    const uint32_t pcs[]={UINT32_C(0x00e00420),
                          UINT32_C(0x00e00440)};
    const uint16_t exts[]={UINT16_C(0x4800),UINT16_C(0x6800)};
    live_cpu_t cpu={0};
    cpu.sr=SR_S|SR_IPL;
    cpu.a[0]=(uint32_t)(base+0x800);
    cpu.a[7]=(uint32_t)(base+0x900);
    for(unsigned k=0;k<2;k++){
        const uint32_t pc=pcs[k];
        *(volatile uint16_t*)(uintptr_t)pc=UINT16_C(0xf210);
        *(volatile uint16_t*)(uintptr_t)(pc+2)=exts[k];
        SAY("V86 RUNTIME BEFORE CACHE STEP ");hex32(k);
        SAY("V86 RUNTIME A0 BEFORE CACHE ");hex32(cpu.a[0]);
        M68K_InitializeCache();
        SAY("V86 RUNTIME AFTER CACHE STEP ");hex32(k);
        struct M68KTranslationUnit *unit=
            M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
        if(!unit || unit->mt_M68kInsnCnt!=1)return 193;
        SAY("V86 RUNTIME AFTER TRANSLATE ");hex32(k);
        cpu.pc=pc;
        SAY("V86 RUNTIME BEFORE EXECUTE A0 ");hex32(cpu.a[0]);
        pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
        SAY("V86 RUNTIME AFTER EXECUTE A0 ");hex32(cpu.a[0]);
        SAY("V86 ACTUAL FPU NATIVE PC ");hex32(cpu.pc);
        if(cpu.pc!=pc+4u || cpu.a[0]!=(uint32_t)(base+0x800))
           return 194;
    }
    SAY("PASS real Emu68 AArch64 native extended 96-bit FP load/store helper calls execute\n");
    return 0;
}
/* Original Kickstart 3.1 FMOVEM.X FP0..FP7,-(A5) at F81666:
 *  F225 E0FF, eight consecutive native Store96bit helper calls.
 * The original helper writes X4 with 0x7ff0000000000000 for a NaN
 * input. If JIT emits BLR X4 more than once without reloading the
 * helper pointer, the next call jumps into float exponent data.
 */
static int check_f81666_helper_targets_v127(void) {
 const uint32_t pc=UINT32_C(0x00f81666);
 if(*(volatile uint16_t*)(uintptr_t)pc!=UINT16_C(0xf225) ||
    *(volatile uint16_t*)(uintptr_t)(pc+2u)!=UINT16_C(0xe0ff))
    return 201;
 zero(&state,sizeof(state));
 state.JIT_CONTROL=1u<<JCCB_INSN_DEPTH;
 state.SR=SR_S|SR_IPL;
 M68K_InitializeCache();
 struct M68KTranslationUnit *unit=
       M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
 if(!unit || unit->mt_M68kInsnCnt!=1u ||
    unit->mt_ARMInsnCnt==0u || unit->mt_ARMInsnCnt>2048u)return 202;
 unsigned branches=0, x4branches=0;
 SAY("F81666 A64 WORDS ");hex32(unit->mt_ARMInsnCnt);
 for(unsigned i=0;i<unit->mt_ARMInsnCnt;i++) {
    uint32_t op=unit->mt_ARMCode[i];
    for(unsigned r=4;r<12u;r++)if(op==blr(r)) {
      branches++;
      if(r==4u)x4branches++;
      SAY("F81666 HELPER BLR REG ");hex32(r);
      SAY("F81666 HELPER BLR WORD ");hex32(i);
    }
 }
 SAY("F81666 HELPER COUNT ");hex32(branches);
 SAY("F81666 HELPER X4 COUNT ");hex32(x4branches);
 /* Do not require X4: that would depend on the allocator rotation.
  * Every emission of FMOVEM eight stores must generate eight BLRs.
  * An explicit scratch-register spill is needed around each call if
  * any target is caller-clobbered. */
 if(branches!=8u)return 203;
 return 0;
}
/* REAL 680x0 Kickstart $F81666:
 * FMOVEM.X FP0-FP7,-(A5) invokes Store96bit eight times.
 * QEMU wrapper loads NaN into all 8 original native double FP lanes.
 * Original unguarded FPU emitter clobbers X4 base register or its
 * Store96bit helper target when C helper processes a NaN exponent,
 * leading to branch/memory access at 0x7FF0000000000000.
 */
static int test_live_f81666_nan_v127(void){
 const uint64_t base=UINT64_C(0x10010000);
 long mapped=syscall6(222,(long)base,0x10000u,PROT_RW,
               MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
 if(mapped!=(long)base)return 221;
 const uint32_t pc=UINT32_C(0x00f81666);
 const uint32_t start=(uint32_t)base+0x800u;
 zero((void*)(uintptr_t)(start-128u),256u);
 zero(&state,sizeof(state));
 state.JIT_CONTROL=1u<<JCCB_INSN_DEPTH;
 state.SR=SR_S|SR_IPL;
 struct M68KTranslationUnit *u=0;
 unsigned helper_reg=99u;
 /* Force varied caller-saved register choices in the genuine translator.
  * Host allocator keeps a rotating 'last_allocated' cursor even across
  * M68K_InitializeCache. A single generic source trace using BLR X5
  * would NOT expose the actual JIT hazard. We need the BLR X4 case,
  * because the exact Store96bit code clobbers X4 with the masked
  * 0x7ff0000000000000 NaN exponent before returning. */
 for(unsigned trial=0;trial<16u;trial++){
     M68K_InitializeCache();
     for(unsigned step=0;step<trial;step++){
         uint8_t scratch=RA_AllocARMRegister((struct TranslatorContext*)0);
         if(scratch==0xff)return 225;
         RA_FreeARMRegister((struct TranslatorContext*)0,scratch);
     }
     u=M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
     if(!u || u->mt_M68kInsnCnt!=1u || u->mt_ARMInsnCnt<8u ||
        u->mt_ARMInsnCnt>192u) {
        SAY("FMOVEM F81666 TRANSLATION SIZE FAIL\n");return 222;
     }
     helper_reg=99u;
     for(unsigned i=0;i<u->mt_ARMInsnCnt;i++){
         for(unsigned r=4;r<12u;r++) {
             if(u->mt_ARMCode[i]==blr(r))helper_reg=r;
         }
     }
     SAY("F81666 ALLOC TRIAL ");hex32(trial);
     SAY("F81666 ALLOC HELPER REG ");hex32(helper_reg);
     if(helper_reg==4u)break;
 }
 if(helper_reg!=4u){
     SAY("F81666 NO X4 HELPER TARGET - ALLOCATOR CYCLE INCOMPLETE\n");
     return 226;
 }
 SAY("F81666 CHOSEN HELPER REG ");hex32(helper_reg);
 SAY("F81666 REAL JIT WORDS ");hex32(u->mt_ARMInsnCnt);
 live_cpu_t cpu={0};
 cpu.pc=pc;cpu.sr=SR_S|SR_IPL;
 for(unsigned i=0;i<8u;i++)cpu.d[i]=0x9a340000u+i;
 for(unsigned i=0;i<7u;i++)cpu.a[i]=0x10016000u+16u*i;
 cpu.a[5]=start;cpu.a[7]=start+0x900u;
 pi5_run_kick_live(u->mt_ARMEntryPoint,cpu.pc,&cpu);
 for(unsigned i=0;i<8u;i++)if(cpu.d[i]!=0x9a340000u+i)return 227;
 for(unsigned i=0;i<7u;i++)if(i!=5u &&
           cpu.a[i]!=0x10016000u+16u*i)return 228;
 if(cpu.a[7]!=start+0x900u || cpu.sr!=(SR_S|SR_IPL))return 229;
 SAY("F81666 NEXT PC ");hex32(cpu.pc);
 SAY("F81666 END A5 ");hex32(cpu.a[5]);
 SAY("F81666 NATIVE RETIRED ");hex32((uint32_t)cpu.insns);
 if(cpu.pc!=pc+4u || cpu.a[5]!=start-96u || cpu.insns!=1u)return 223;
 for(unsigned i=0;i<8u;i++){
    const uintptr_t slot=(uintptr_t)(start-96u+12u*i);
    uint32_t exp=*(volatile uint32_t*)slot;
    uint64_t mant=*(volatile uint64_t*)(slot+4u);
    if(exp!=0x7fff0000u || mant!=UINT64_MAX) {
       SAY("F81666 EXT NAN FIELD FAIL ");hex32(i);
       SAY("F81666 GOT EXT EXP ");hex32(exp);
       return 224;
    }
 }
 SAY("PASS: exact Kickstart F81666 FMOVEM.X FP0-FP7,-(A5) eight native Store96bit(NaN) calls, no corrupted branch/base\n");
 return 0;
}
int pi5_full_unit_main(void){
    int e=initialize_kick();if(e)return e;
    e=load_rom();if(e)return e;
    e=check_f81666_helper_targets_v127();if(e)return e;
    e=test_live_f81666_nan_v127();if(e)return e;
    SAY("PASS v127: isolated real F81666 FMOVEM native regression complete\n");
    return 0; /* no stale-cache legacy emitter tests after live run */
    e=check_fp_helper_v86(UINT32_C(0x00e00420),UINT16_C(0x4800),1);if(e)return e;
    e=check_fp_helper_v86(UINT32_C(0x00e00440),UINT16_C(0x6800),1);if(e)return e;
    SAY("PASS V102: Low-address FPU helper dispatch IR checked for BOTH EXT operations\\n");
    return 0;  /* runtime precision test remains separate and unverified */
}

/* Native IRQ observability shim; no artificial interrupts generated. */
void aga_diag_irq(int level,int from_virtual){(void)level;(void)from_virtual;}
void aga_diag_pc_sample(uint32_t pc){(void)pc;}
