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


/* CINVA IC is the non-privileged ARM-system-register subset of the real
 * Kickstart CINVA BC at F80CBE. It uses the identical Emu68
 * trampoline_icache_invalidate -> invalidate_instruction_cache ->
 * icache_epilogue dynamic continuation, without the all-DCache EL1 op
 * that Linux usermode cannot execute.
 */
extern uint32_t icache_epilogue[256];
static int test_cinva_epilogue(void) {
    uintptr_t ep=(uintptr_t)&icache_epilogue[0];
    uintptr_t ep_page=ep&~(uintptr_t)4095u;
    SAY("CINVA_EPILOGUE_ADDRESS ");hex32((uint32_t)ep);
    if((ep>>12)!=((ep+1023u)>>12))return 51;
    long mp=syscall6(226,(long)ep_page,4096,7,0,0,0);
    if(mp!=0){SAY("FAIL: cannot enable test-only executable BSS page\n");return 52;}
    uint32_t pc=(uint32_t)(KICK_E0+0x0700u);
    *(volatile uint16_t *)(uintptr_t)pc=0xf498u; /* CINVA IC, all */
    struct M68KTranslationUnit *unit=M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
    if(!unit || !unit->mt_ARMInsnCnt){SAY("FAIL: no CINVA unit\n");return 53;}
    live_cpu_t cpu={0};
    cpu.pc=pc;cpu.sr=SR_S|SR_IPL;cpu.a[7]=0x400u;
    uint32_t unsupported_before=unsupported_test_calls;
    pi5_run_kick_live(unit->mt_ARMEntryPoint,cpu.pc,&cpu);
    SAY("CINVA_AFTER_PC ");hex32(cpu.pc);
    SAY("CINVA_AFTER_INSNS ");hex32((uint32_t)cpu.insns);
    SAY("CINVA_TEST_UNSUPPORTED ");hex32(unsupported_test_calls-unsupported_before);
    if(cpu.pc!=pc+2u || cpu.insns!=1u)return 54;
    SAY("PASS: native Emu68 CINVA IC dynamically copied and executed RX continuation\n");
    return 0;
}


/* Real ROM $F8027E: MOVE.L D0,(A3); translate without executing,
 * recording ARM code to determine exact bus-fault instruction shape.
 */
static int test_memprobe_emit(void) {
    uint32_t pcs[] = {0xf803d4u,0xf803deu,0xf803e4u,0xf803e6u,0xf803e8u,0xf803eau,0xf803ecu,0xf803eeu,0xf803f2u,0xf803f6u,0xf803fcu,0xf803feu,0xf80402u,0xf80406u};
    const char *paths[] = {
        "/tmp/frf_rom_f803d4_arm.bin",
        "/tmp/frf_rom_f803de_arm.bin",
        "/tmp/frf_rom_f803e4_arm.bin",
        "/tmp/frf_rom_f803e6_arm.bin",
        "/tmp/frf_rom_f803e8_arm.bin",
        "/tmp/frf_rom_f803ea_arm.bin",
        "/tmp/frf_rom_f803ec_arm.bin",
        "/tmp/frf_rom_f803ee_arm.bin",
        "/tmp/frf_rom_f803f2_arm.bin",
        "/tmp/frf_rom_f803f6_arm.bin",
        "/tmp/frf_rom_f803fc_arm.bin",
        "/tmp/frf_rom_f803fe_arm.bin",
        "/tmp/frf_rom_f80402_arm.bin",
        "/tmp/frf_rom_f80406_arm.bin",
    };
    for (unsigned i=0;i<sizeof(pcs)/sizeof(pcs[0]);i++) {
        uint32_t pc=pcs[i];
        struct M68KTranslationUnit *unit=M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
        if(!unit || unit->mt_ARMInsnCnt==0 || unit->mt_ARMInsnCnt>256)return 60;
        SAY("PROBE_PC ");hex32(pc);
        SAY("PROBE_ARM_INSNS ");hex32(unit->mt_ARMInsnCnt);
        SAY("PROBE_GUEST_INSNS ");hex32(unit->mt_M68kInsnCnt);
        long fd=syscall6(56,-100,(long)(uintptr_t)paths[i],577,0644,0,0);
        if(err(fd))return 61;
        long size=(long)unit->mt_ARMInsnCnt*4L;
        long done=syscall6(64,fd,(long)(uintptr_t)unit->mt_ARMCode,size,0,0,0);
        syscall6(57,fd,0,0,0,0,0);
        if(done!=size)return 62;
    }
    SAY("PASS: actual Kickstart C-region probe loop translated to native AArch64 code\n");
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
    e=test_cinva_epilogue();
    if(e)return e;
    return test_memprobe_emit();
}
