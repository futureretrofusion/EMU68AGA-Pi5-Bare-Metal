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
    uint32_t d0,d1,pc,sr;
    uint64_t insns;
    uint32_t a7,d2,d5,a0;
} kick_capture_t;
extern void pi5_run_kick_five(void *entry,uint32_t pc,kick_capture_t *out);
static int run_kick_five(void) {
    const uint32_t entry[5]={0x00f800d2,0x00f800d6,0x00f800dc,
                             0x00f800de,0x00f800e0};
    const uint16_t words[5]={0x4ff8,0x41f9,0x72ff,0x7401,0x7a00};
    const uint32_t next[5]={0x00f800d6,0x00f800dc,0x00f800de,
                            0x00f800e0,0x00f800e2};
    kick_capture_t c={0};
    c.sr=SR_S|SR_IPL;
    for(unsigned i=0;i<5u;i++) {
        if(c.pc!=0 && c.pc!=entry[i]){
            SAY("FAIL: guest 68K PC did not reach next real Kickstart opcode\n");return 20;
        }
        if(*(volatile uint16_t *)(uintptr_t)entry[i]!=words[i]){
            SAY("FAIL: actual ROM opcode changed unexpectedly\n");return 21;
        }
        struct M68KTranslationUnit *unit =
            M68K_GetTranslationUnit((uint16_t *)(uintptr_t)entry[i]);
        if(!unit || unit->mt_M68kInsnCnt!=1u || unit->mt_ARMInsnCnt==0u ||
           unit->mt_M68kAddress!=entry[i] ||
           (uintptr_t)unit->mt_ARMEntryPoint!=
              ((uintptr_t)&unit->mt_ARMCode[0]|EXEC_ALIAS_BIT) ||
           jit_sync_fail || unsupported_test_calls) {
            SAY("FAIL: real Kickstart instruction translation or native JIT alias\n");return 22;
        }
        pi5_run_kick_five(unit->mt_ARMEntryPoint,entry[i],&c);
        if(c.pc!=next[i] || c.insns!=i+1u){
            SAY("FAIL: Kickstart native JIT step PC / instruction counter\n");
            SAY("GUEST PC: ");hex32(c.pc);
            return 23;
        }
        if(M68K_VerifyUnitCRC32(unit)!=unit || unsupported_test_calls){
            SAY("FAIL: Kickstart block CRC or unsupported Emu68 runtime stub\n");return 24;
        }
        SAY("PASS: Kickstart real JIT instruction at ");
        hex32(entry[i]);
    }
    SAY("KICKSTART_FIVE_NEXT_PC=");hex32(c.pc);
    SAY("KICKSTART_FIVE_A7=");hex32(c.a7);
    SAY("KICKSTART_FIVE_A0=");hex32(c.a0);
    SAY("KICKSTART_FIVE_D1=");hex32(c.d1);
    SAY("KICKSTART_FIVE_D2=");hex32(c.d2);
    SAY("KICKSTART_FIVE_D5=");hex32(c.d5);
    SAY("KICKSTART_FIVE_INSN_COUNT=");hex32((uint32_t)c.insns);
    if(c.a7!=0x400u || c.a0!=0xf80000u ||
       c.d1!=0xffffffffu || c.d2!=1u || c.d5!=0u ||
       c.pc!=0xf800e2u || c.insns!=5u) {
        SAY("FAIL: Emu68 five Kickstart instruction register state\n");return 25;
    }
    SAY("PASS: actual Kickstart first five 68K instructions via native Emu68 JIT\n");
    SAY("GATED: full Kickstart initialization needs chipram/Paula/CIA/AGA exceptions\n");
    return 0;
}
int pi5_full_unit_main(void) {
    int e=initialize_kick();
    if(e)return e;
    e=load_rom();
    if(e)return e;
    return run_kick_five();
}
