/* SPDX-License-Identifier: MIT
 * QEMU BE Emu68 M68K_GetTranslationUnit integration harness.
 * The original AGA 1.119 translator / opcode emitters / CRC algorithms are
 * linked. Test-only Linux memory mapping, allocator and console shims replace
 * bare-metal hardware; NOT the Pi5 boot runtime.
 */
#include <stddef.h>
#include <stdint.h>
#include "M68k.h"
#include "tlsf.h"
#include "pi5_rom_bus_v126.h"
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
void *jit_tlsf;
void *tlsf;
int debug_not_implemented=0;
static int jit_sync_fail=0;
extern volatile uint32_t unsupported_test_calls;

static void zero(void *out,size_t n) {
    unsigned char *p=out;
    for(size_t i=0;i<n;i++) p[i]=0;
}
/* QEMU test links the ORIGINAL Emu68 TLSF allocator; no replacement
 * allocator or no-op free permitted in this test. */
void bzero(void *mem,size_t n) {uint8_t *b=mem;while(n--)*b++=0;}
void *memcpy(void *dest,const void *src,size_t n) {
    uint8_t *d=dest;const uint8_t *s=src;while(n--)*d++=*s++;return dest;
}
void LRU_InvalidateByM68kAddress(uint32_t addr){(void)addr;}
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
    jit_tlsf=tlsf_init_with_memory((void*)WRITER_ADDR,ARENA_SIZE);
    tlsf=tlsf_init_with_memory(normal_heap,sizeof(normal_heap));
    if(!jit_tlsf || !tlsf)return 9;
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


/* Original 1 MiB Kickstart ROM hardware source $F81566: BEQ.S -40
 * (opcode 67D8), target $F81540 when Z=1, else $F81568.
 * This is NOT the 512 KiB kick31.rom from other downloads.
 * Repeatedly execute exact native BE JIT, validate x18/guest PC
 * and preserved 68K register state.
 */
static int test_real_kick_f81566_branch_v121(void) {
    const uint32_t pc=0x00f81566u;
    if (*(volatile uint16_t*)(uintptr_t)pc!=0x67d8u) {
        SAY("FAIL: actual 1MiB ROM $F81566 not 67D8\n");
        hex32(*(volatile uint16_t*)(uintptr_t)pc);
        return 110;
    }
    struct M68KTranslationUnit *unit=
        M68K_GetTranslationUnit((uint16_t *)(uintptr_t)pc);
    if (!unit || unit->mt_M68kInsnCnt!=1u) return 111;
    live_cpu_t c={0};
    c.pc=pc;c.a[6]=0x00f81600u;c.a[7]=0x10010200u;
    c.sr=SR_S|SR_IPL;
    for(unsigned i=0;i<32768u;i++) {
        c.pc=pc;
        c.sr=SR_S|SR_IPL|((i&1u)?SR_Z:0u);
        pi5_run_kick_live(unit->mt_ARMEntryPoint,c.pc,&c);
        const uint32_t expected=(i&1u)?0x00f81540u:0x00f81568u;
        if(c.pc!=expected || c.a[6]!=0x00f81600u ||
           c.insns!=(uint64_t)i+1u) {
            SAY("FAIL: real 1MiB ROM BEQ unexpected PC ");
            hex32(c.pc);
            return 112;
        }
    }
    if(jit_sync_fail || unsupported_test_calls) return 114;
    SAY("PASS: real 1MiB Kickstart $F81566 67D8 BEQ native ARM64 32768 iterations, Z=0/1 and x18 intact\n");
    return 0;
}

/* 8192 unique one-opcode native JIT units, over 2x arena capacity.
 * Requires real donor TLSF allocation, eviction, realloc and free.
 * A bump allocator or no-op tlsf_free fails deterministically.
 */
/* Pi5 hardware v1.21 actually loops at $FAD368:
 * MOVE.W ($DFF006,A4),D1; CMP.B D2,D1; BLS.S $FAD368.
 * Run ORIGINAL Kickstart native A64 JIT for all 3 real opcodes,
 * not an approximation of the 68K translator. Synthetic host page
 * models each VHPOSR response; native Pi5 uses MMIO v122 read handler.
 */
static int test_real_fad368_native_beam_v122(void) {
    const uint32_t pc[3]={0x00fad368u,0x00fad36au,0x00fad36cu};
    const uint16_t op[3]={0x3214u,0xb202u,0x63fau};
    struct M68KTranslationUnit *unit[3]={0};
    long map=syscall6(222,0x00dff000u,PAGE,PROT_RW,
        MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(map!=0x00dff000u)return 130;
    for(unsigned i=0;i<3u;i++){
        if(*(volatile uint16_t*)(uintptr_t)pc[i]!=op[i])return 131;
        unit[i]=M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc[i]);
        if(!unit[i] || unit[i]->mt_M68kInsnCnt!=1u)return 132;
    }
    const uint16_t beam[]={0u,1u,24u,25u,63u,130u,226u};
    for(unsigned n=0;n<sizeof(beam)/sizeof(beam[0]);n++) {
        *(volatile uint16_t*)(uintptr_t)0x00dff006u=beam[n];
        live_cpu_t c={0};
        c.pc=pc[0];c.sr=SR_S|SR_IPL;c.a[4]=0x00dff006u;
        c.a[7]=0x10010200u;c.d[2]=24u;
        pi5_run_kick_live(unit[0]->mt_ARMEntryPoint,c.pc,&c);
        if(c.pc!=pc[1] || (c.d[1]&0xffffu)!=beam[n])return 133;
        pi5_run_kick_live(unit[1]->mt_ARMEntryPoint,c.pc,&c);
        if(c.pc!=pc[2])return 134;
        pi5_run_kick_live(unit[2]->mt_ARMEntryPoint,c.pc,&c);
        const uint32_t want=(beam[n]<=24u)?pc[0]:0x00fad36eu;
        if(c.pc!=want || c.insns!=3u || c.a[4]!=0x00dff006u) {
            SAY("FAIL native real ROM VHPOSR branch; actual next PC ");
            hex32(c.pc);return 135;
        }
    }
    if(jit_sync_fail || unsupported_test_calls)return 136;
    SAY("PASS: genuine 1MiB Kickstart FAD368 MOVE.W VHPOSR/CMP.B/BLS native ARM64 executes 7 beam phases with correct loop/exit\n");
    return 0;
}

static int test_donor_tlsf_native_reclaim_v121(void) {
    volatile uint16_t *stream=(volatile uint16_t*)(uintptr_t)(KICK_E0+0x2000u);
    const unsigned count=8192;
    for(unsigned i=0;i<count;i++)stream[i]=0x7000u; /* MOVEQ #0,D0 */
    uintptr_t start_free=tlsf_get_free_size(jit_tlsf);
    if(start_free<128000u)return 120;
    for(unsigned i=0;i<count;i++) {
        uint32_t pc=KICK_E0+0x2000u+i*2u;
        struct M68KTranslationUnit *unit=
             M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
        if(!unit || !unit->mt_ARMEntryPoint || !unit->mt_ARMInsnCnt) {
            SAY("FAIL: native real TLSF allocation under 8192-unit pressure\n");
            hex32(i);return 121;
        }
        if((i&1023u)==0u) {
            SAY("TLSF_NATIVE_UNIT ");hex32(i);
            SAY("TLSF_NATIVE_FREE ");hex32((uint32_t)tlsf_get_free_size(jit_tlsf));
        }
        if((i&31u)==0u) {
            live_cpu_t cpu={0};
            cpu.pc=pc;cpu.sr=SR_S|SR_IPL;cpu.a[7]=0x10010200u;
            pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
            if(cpu.pc!=pc+2u || cpu.insns!=1u || cpu.d[0]!=0u) {
                SAY("FAIL: native JIT after donor TLSF reuse\n");
                hex32(cpu.pc);return 122;
            }
        }
    }
    if(jit_sync_fail || unsupported_test_calls)return 123;
    SAY("PASS: 8192 real native JIT units with donor TLSF reclaim/real execution\n");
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
    cpu.pc=caller;cpu.sr=SR_S|SR_IPL;cpu.a[7]=stack_base;
    struct M68KTranslationUnit *unit=
        M68K_GetTranslationUnit((uint16_t *)(uintptr_t)caller);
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
    return 0;
}


/* Test EXACT unmodified Kickstart 3.1 instructions at the new
 * hardware failure path with real native AArch64 BE Emu68 JIT.
 * Linux QEMU provides CIA-A bytes, not the real Pi5 AGA bus.
 */
static int test_real_fef_floppy_probe_v111(void) {
    const uint32_t btst=0xfef32cu;
    const uint32_t bne=0xfef334u;
    const uint32_t bsr=0xfef336u;
    const uint32_t dbf=0xfef338u;
    const uint32_t rts=0xfef3c4u;
    const uint32_t stack_base=0x10010280u;
    long map=syscall6(222,0xbfe000u,4096u,PROT_RW,
                    MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(map!=0xbfe000u) { SAY("FAIL CIA-A shadow QEMU MMIO mapping\n");return 90; }
    *(volatile uint8_t *)(uintptr_t)0xbfe001u=0xc0u;
    live_cpu_t c={0};
    c.pc=btst;
    c.sr=SR_S|SR_IPL;
    c.a[7]=stack_base;
    c.d[2]=0x28u;
    struct M68KTranslationUnit *unit=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)btst);
    if(!unit||unit->mt_M68kInsnCnt!=1u)return 91;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,c.pc,&c);
    SAY("FEF32C BTST NXT: ");hex32(c.pc);
    SAY("FEF32C BTST SR: ");hex32(c.sr);
    if(c.pc!=bne || !(c.sr&4u) || c.d[2]!=0x28u) return 92;
    c.pc=bne;
    unit=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)bne);
    if(!unit || unit->mt_M68kInsnCnt!=1u)return 93;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,c.pc,&c);
    SAY("FEF334 BNE Z=1 NXT: ");hex32(c.pc);
    if(c.pc!=bsr)return 94;
    c.pc=bsr;
    unit=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)bsr);
    if(!unit || unit->mt_M68kInsnCnt!=1u)return 95;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,c.pc,&c);
    SAY("FEF336 BSR NXT: ");hex32(c.pc);
    SAY("FEF336 BSR SP: ");hex32(c.a[7]);
    SAY("FEF336 BSR RET: ");hex32(*(volatile uint32_t *)(uintptr_t)c.a[7]);
    if(c.pc!=0xfef3a0u || c.a[7]!=stack_base-4u ||
       *(volatile uint32_t *)(uintptr_t)c.a[7]!=dbf)return 96;
    c.pc=rts;
    unit=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)rts);
    if(!unit || unit->mt_M68kInsnCnt!=1u)return 97;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,c.pc,&c);
    SAY("FEF3C4 RTS NXT: ");hex32(c.pc);
    if(c.pc!=dbf || c.a[7]!=stack_base)return 98;
    c.pc=dbf;c.d[2]=0x28u;
    unit=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)dbf);
    if(!unit || unit->mt_M68kInsnCnt!=1u)return 99;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,c.pc,&c);
    SAY("FEF338 DBF LOOP NXT: ");hex32(c.pc);
    SAY("FEF338 DBF D2: ");hex32(c.d[2]);
    if(c.pc!=btst || c.d[2]!=0x27u)return 100;
    c.pc=dbf;c.d[2]=0u;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,c.pc,&c);
    SAY("FEF338 DBF END NXT: ");hex32(c.pc);
    SAY("FEF338 DBF END D2: ");hex32(c.d[2]);
    if(c.pc!=0xfef33cu || (c.d[2]&65535u)!=65535u)return 101;
    SAY("PASS: REAL Kickstart FEF32C -> FEF334 -> FEF336 -> FEF3C4 -> FEF338 JIT DBF/BNE/BSR/RTS\n");
    return 0;
}

/* Exact Pi5 hardware guest A7 $08002338 from v1.10 photo,
 * using real Emu68 BE JIT and original FEF336 BSR / FEF3C4 RTS. */
static int test_real_fef_pi5_stack_v111(void) {
    const long guest_fast=0x08000000u, guest_len=0x4000u;
    long mapped=syscall6(222,guest_fast,guest_len,PROT_RW,
                      MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if(mapped!=guest_fast) {SAY("FAIL Pi5-style guest Fast RAM mmap\n");return 120;}
    const uint32_t stack_base=0x08002338u;
    live_cpu_t c={0};
    c.pc=0xfef336u;
    c.sr=SR_S|SR_IPL|4u;
    c.a[7]=stack_base;
    c.d[2]=0x28u;
    *(volatile uint32_t *)(uintptr_t)(stack_base-4u)=0x12345678u;
    struct M68KTranslationUnit *u=
        M68K_GetTranslationUnit((uint16_t *)(uintptr_t)c.pc);
    if(!u||u->mt_M68kInsnCnt!=1u)return 121;
    pi5_run_kick_live(u->mt_ARMEntryPoint,c.pc,&c);
    const uint32_t word=*(volatile uint32_t *)(uintptr_t)c.a[7];
    SAY("PI5_REAL_A7 BSR NEW SP ");hex32(c.a[7]);
    SAY("PI5_REAL_A7 BSR RET ");hex32(word);
    if(c.pc!=0xfef3a0u||c.a[7]!=stack_base-4u||word!=0xfef338u)return 122;
    c.pc=0xfef3c4u;
    u=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)c.pc);
    if(!u||u->mt_M68kInsnCnt!=1u)return 123;
    pi5_run_kick_live(u->mt_ARMEntryPoint,c.pc,&c);
    SAY("PI5_REAL_A7 RTS PC ");hex32(c.pc);
    SAY("PI5_REAL_A7 RTS SP ");hex32(c.a[7]);
    if(c.pc!=0xfef338u||c.a[7]!=stack_base)return 124;
    SAY("PASS: exact v110 Pi5 A7 $08002338 native Emu68 ROM BSR/RTS\n");
    return 0;
}


/* Stress test of the EXACT Kickstart early loop from v1.12 hardware crash.
 * F8E11E TST.B $BFE001, F8E124 SUBQ.L #1,D0,
 * F8E126 BNE.S $F8E11E, with D0 initially $20000.
 * Real Pi5 GCC15 JIT objects, original user ROM bytes, CIAA mock
 * $C0, complete 131072 iterations / 393216 native JIT calls.
 * Not a simulation of actual Pi5 MMU/IRQ or native ExecutionLoop.
 */
static int test_early_cia_poll_full_v113(void) {
    const uint32_t test=0x00f8e11eu,subq=0x00f8e124u;
    const uint32_t branch=0x00f8e126u,exitpc=0x00f8e128u;
    struct M68KTranslationUnit *t=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)test);
    struct M68KTranslationUnit *q=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)subq);
    struct M68KTranslationUnit *b=M68K_GetTranslationUnit((uint16_t *)(uintptr_t)branch);
    if(!t || !q || !b || t->mt_M68kInsnCnt!=1u ||
       q->mt_M68kInsnCnt!=1u || b->mt_M68kInsnCnt!=1u)return 150;
    *(volatile uint8_t *)(uintptr_t)0xbfe001u=0xc0u;
    live_cpu_t c={0};
    c.pc=test;c.sr=SR_S|SR_IPL;c.d[0]=0x20000u;
    c.a[7]=0x08002338u;
    for(uint32_t i=0;i<0x20000u;i++) {
        c.pc=test;
        pi5_run_kick_live(t->mt_ARMEntryPoint,c.pc,&c);
        if(c.pc!=subq || (c.sr&4u))return 151;
        pi5_run_kick_live(q->mt_ARMEntryPoint,c.pc,&c);
        if(c.pc!=branch || c.d[0]!=0x1ffffu-i)return 152;
        pi5_run_kick_live(b->mt_ARMEntryPoint,c.pc,&c);
        if(c.pc != (i==0x1ffffu?exitpc:test))return 153;
        if((i&0x7fffu)==0x7fffu) {
            SAY("F8E126 BNE loop progress ");hex32(i+1u);
        }
    }
    if(c.pc!=exitpc || c.d[0]!=0u)return 154;
    SAY("PASS: real Kickstart Pi5 BE JIT early loop TST.B CIAA / SUBQ / BNE 131072 iterations\n");
    return 0;
}

/* Actual 1MiB Kickstart RAM-detection loop $F80272 writes
 * MOVE.L D1,(A3) to $F80000 on the first ROM page boundary.
 * QEMU test maps ROM as RW only to inspect GENERATED code/side effects.
 * Pi5 physical ROM remains READ-ONLY in the native runtime.
 */
static int test_genuine_kick_romprobe_v126(void) {
 const uint32_t pc=0x00f80272u;
 const uint32_t orig=*(volatile uint32_t*)(uintptr_t)0x00f80000u;
 if(*(volatile uint16_t*)(uintptr_t)pc!=0x2681u)return 161;
 struct M68KTranslationUnit *u=
    M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
 if(!u || u->mt_M68kInsnCnt!=1u || !u->mt_ARMInsnCnt)return 162;
 SAY("KICK_ROM_PROBE_68K_PC ");hex32(pc);
 SAY("KICK_ROM_PROBE_ARM_WORDS ");hex32(u->mt_ARMInsnCnt);
 for(unsigned i=0;i<u->mt_ARMInsnCnt;i++) {
     SAY("KICK_ROM_PROBE_A64 ");hex32(__builtin_bswap32(u->mt_ARMCode[i]));
 }
 /* This actual JIT-generated STORE (not a handpicked standalone
  * instruction) must be accepted by the Pi5 ROM bus decoder.
  * QEMU runs a physically RW ROM fixture so the A64 compiler output
  * is inspected before executing it; Pi5 hardware ROM stays RO. */
 unsigned matched=0u;
 for(unsigned i=0;i<u->mt_ARMInsnCnt;i++) {
     uint32_t op=__builtin_bswap32(u->mt_ARMCode[i]);
     uint32_t rt=op&31u,rn=(op>>5)&31u;
     if(rn==31u || rt==31u)continue;
     uint64_t regs[31]={0};
     regs[rn]=0x00f80000u;
     regs[rt]=0xf2d4b689u;
     pi5_rom_bus_store_v126_t cmd={0};
     if(pi5_rom_bus_decode_v126(op,0x9600004full,
             0x00f80000u,0x1020001000ull+i*4u,regs,&cmd)) {
         if(cmd.far!=0x00f80000u || cmd.size!=4u ||
            cmd.rt!=rt || cmd.rn!=rn) return 164;
         matched++;
         SAY("PASS QEMU: original 68K F80272 actual generated A64 store accepted by v126 ROM-bus decoder\n");
     }
 }
 if(matched!=1u)return 165;
 live_cpu_t c={0};
 c.pc=pc;c.sr=SR_S|SR_IPL;
 c.a[3]=0x00f80000u;c.a[7]=0x08002338u;
 c.d[1]=0xf2d4b689u;
 pi5_run_kick_live(u->mt_ARMEntryPoint,c.pc,&c);
 const uint32_t now=*(volatile uint32_t*)(uintptr_t)0x00f80000u;
 *(volatile uint32_t*)(uintptr_t)0x00f80000u=orig;
 SAY("KICK_ROM_PROBE_RETURN_PC ");hex32(c.pc);
 SAY("KICK_ROM_PROBE_BUS_WRITE ");hex32(now);
 SAY("KICK_ROM_PROBE_INITIAL_ROM ");hex32(orig);
 if(c.pc!=pc+2u || c.insns!=1u || c.a[3]!=0x00f80000u ||
    now!=0xf2d4b689u || orig==now || c.d[1]!=0xf2d4b689u)
    return 163;
 SAY("PASS: actual Kickstart F80272 MOVE.L D1,(A3) native A64 emits ROM write at F80000\n");
 return 0;
}
int pi5_full_unit_main(void) {
    int e=initialize_kick();
    if(e)return e;
    e=load_rom();
    if(e)return e;
    e=test_live();
    if(e)return e;
    e=test_movec_kickstart();
    if(e)return e;
    e=test_real_kickstart_bsr_rts();
    if(e)return e;
    e=test_real_fef_floppy_probe_v111();
    if(e)return e;
    e=test_real_fef_pi5_stack_v111();
    if(e)return e;
    e=test_real_kick_f81566_branch_v121();
    if(e)return e;
    e=test_early_cia_poll_full_v113();
    if(e)return e;
    e=test_real_fad368_native_beam_v122();
    if(e)return e;
    e=test_genuine_kick_romprobe_v126();
    if(e)return e;
    return test_donor_tlsf_native_reclaim_v121();
}
