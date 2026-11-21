/* SPDX-License-Identifier: MIT
 * Symbols unneeded for the four-opcode test but referenced by Emu68's
 * all-opcode dispatch. Every unsupported runtime call increments a counter.
 * These are NOT production replacements for the corresponding Emu68 functions.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include "M68k.h"
#include "support.h"
#include "cache.h"

volatile uint32_t unsupported_test_calls = 0;
volatile uint32_t pi5_stub_last_id_v61 = 0;
volatile uintptr_t pi5_stub_last_lr_v61 = 0;
/* Diagnostics only. An unsupported stub remains unsupported: no behavior
 * change and no silent success. IDs:
 * 1 flush; 2 i-invalidate; 3 guest cache invalidate
 * 4 disasm open; 5 disasm close; 6 disasm print; 7 vkprintf
 * 8 load96; 9 store96; 10 pow10; 11 log10; 12 math; 13 remquo; 14 sincos.
 */
__attribute__((noinline))
static void unused_path(unsigned id,uintptr_t lr) {
    unsupported_test_calls++;
    pi5_stub_last_id_v61=id;
    pi5_stub_last_lr_v61=lr;
}
#define NOTE_STUB(id) unused_path((id),(uintptr_t)__builtin_return_address(0))

/* Native Pi5 cache maintenance, compatible with the pinned Emu68
 * support.c. This file is a VERSIONED local compatibility shim; the donor
 * remains unmodified. Calls are reached by JIT guest cache invalidation
 * ($F803EA in the original 3.1 ROM probe).
 *
 * In this Pi5 port cache_read_{8,16,32,64} directly accesses mapped guest
 * memory; there is NO separate emulated IC/DC software cache to purge.
 * invalidate_instruction_cache() also calls LRU_InvalidateAll() itself.
 *
 * Host I-cache must be invalidated after code publication: do not make
 * these normal paths fatal "unsupported_test_calls" anymore.
 */
#define FRF_JIT_WRITER_VA UINT64_C(0x20000000)
#define FRF_JIT_EXEC_VA UINT64_C(0x1020000000)
#define FRF_JIT_APERTURE UINT64_C(0x00200000)

volatile uint64_t pi5_cache_clean_calls_v61;
volatile uint64_t pi5_icache_invalidate_calls_v61;
volatile uint64_t pi5_guest_cache_invalidate_calls_v61;

static uintptr_t frf_cache_line_v61(unsigned instruction) {
    uintptr_t ctr=0u;
    __asm__ volatile("mrs %0,ctr_el0":"=r"(ctr));
    const unsigned l=instruction?(unsigned)(ctr&15u):(unsigned)((ctr>>16)&15u);
    return (uintptr_t)4u << l;
}
/* Original Emu68 clean+invalidate to PoC, preserving dirty JIT/data lines.
 * Set/way invalidate-only is intentionally avoided.
 */
void arm_flush_cache(uintptr_t addr,uint32_t n) {
    if(!n)return;
    if((uintptr_t)n>UINTPTR_MAX-addr){NOTE_STUB(1);return;}
    const uintptr_t dline=frf_cache_line_v61(0u);
    const uintptr_t end=addr+n;
    __asm__ volatile("dsb ishst" ::: "memory");
    for(uintptr_t a=addr&~(dline-1u);a<end;a+=dline)
        __asm__ volatile("dc civac,%0"::"r"(a):"memory");
    __asm__ volatile("dsb ish" ::: "memory");
    pi5_cache_clean_calls_v61++;
}
/* Invalidate to PoU, on EXECUTABLE VA, not its writable alias.
 * This matches the separate writer/RX page tables at 0x20000000 and
 * 0x1020000000 in the native Pi5 mmu_setup. Other ranges are 1:1.
 */
void arm_icache_invalidate(uintptr_t addr,uint32_t n) {
    if(!n)return;
    if((uintptr_t)n>UINTPTR_MAX-addr){NOTE_STUB(2);return;}
    if(addr>=FRF_JIT_WRITER_VA &&
       addr<FRF_JIT_WRITER_VA+FRF_JIT_APERTURE) {
        if((uintptr_t)n>FRF_JIT_WRITER_VA+FRF_JIT_APERTURE-addr) {
            NOTE_STUB(2);return;
        }
        addr=FRF_JIT_EXEC_VA+(addr-FRF_JIT_WRITER_VA);
    }
    const uintptr_t iline=frf_cache_line_v61(1u);
    const uintptr_t end=addr+n;
    __asm__ volatile("dsb ish" ::: "memory");
    for(uintptr_t a=addr&~(iline-1u);a<end;a+=iline)
        __asm__ volatile("ic ivau,%0"::"r"(a):"memory");
    __asm__ volatile("dsb ish\nisb" ::: "memory");
    pi5_icache_invalidate_calls_v61++;
}
/* Guest cache control: Emu68's generic cache read helpers on this
 * platform bypass donor software IC/DC cache; no dirty guest cache lines
 * exist in those helpers. Invalidate actual host I-cache when guest
 * requests an I-cache purge. Data cache coherence is already maintained
 * on direct mapped RAM by AArch64 hardware and dsb.
 * Never drop dirty host lines with DC ISW.
 */
void cache_invalidate_all(enum CacheType type) {
    if(type==ICACHE) {
        __asm__ volatile("dsb ish\nic iallu\ndsb ish\nisb" ::: "memory");
    } else if(type==DCACHE) {
        __asm__ volatile("dsb ish" ::: "memory");
    } else {
        NOTE_STUB(3);return;
    }
    pi5_guest_cache_invalidate_calls_v61++;
}
void disasm_open(void) { NOTE_STUB(4); }
void disasm_close(void) { NOTE_STUB(5); }
void disasm_print(uint16_t *src,uint16_t cnt,uint32_t *arm,size_t len,uint32_t *start) {
    (void)src;(void)cnt;(void)arm;(void)len;(void)start;NOTE_STUB(6);
}
void vkprintf_pc(putc_func putc_f,void *data,const char *fmt,va_list args) {
    (void)putc_f;(void)data;(void)fmt;(void)args;NOTE_STUB(7);
}
int dcache_mask_bits=6;

/* Correct but nonoptimizing fallback used only if the block needs an
 * immediate: Emu68's normal number_to_mask fast path is skipped.
 */
/* Restored original pinned Emu68 AArch64 logical-immediate encoder.
 * v44 stub returned 0 always and emitted an invalid 0x1200FE88
 * for Kickstart MOVEC D1,CACR at $F80C9E.
 */
uint32_t number_to_mask(uint32_t value)
{
    /* Handle special cases */
    if (value == 0 || value == 0xFFFFFFFF) {
        return 0;
    }

    /* Find repeating pattern */
    uint32_t pattern = value;
    int pattern_len = 32;

    // Try pattern lengths: 16, 8, 4, 2 (powers of 2)
    for (int len = 16; len >= 2; len >>= 1) {
        uint32_t mask = (1U << len) - 1;
        uint32_t chunk = pattern & mask;
        uint32_t test_pattern = value;
        uint32_t stop = 0xffffffff;

        int is_repeating = 1;
        do {
            if ((test_pattern & mask) != chunk) {
                is_repeating = 0;
                break;
            }
            test_pattern >>= len;
            stop >>= len;
        } while(stop != 0);

        if (is_repeating) {
            pattern = chunk;
            pattern_len = len;
        }
        else break;
    }

    int ones_count = __builtin_popcount(pattern);
    if (ones_count == 0 || ones_count == pattern_len) {
        return 0; // All zeros or all ones in pattern
    }

    uint32_t rotated = pattern;
    int rotation = 0;

    for (int r = 0; r < pattern_len; r++) {
        // Check if current rotation has contiguous 1s
        uint32_t temp = rotated;

        rotated = (rotated << 1) | (rotated >> (pattern_len - 1));
        rotated &= (1ULL << pattern_len) - 1;

        /* The last bit of the pattern must be 0 and the first bit of the pattern must be 1 */
        if (temp & 1 && !(temp & (1 << (pattern_len - 1))))
        {
            /* The patter position might be correct now. Check if the ones are in a single sequence */
            int first_one = __builtin_ctz(temp);
            int last_one = 31 - __builtin_clz(temp);
            int width = 1 + last_one - first_one;
            rotation = r;

            if (width == ones_count)
                break;
            else
            {
                return 0;
            }
        }
    }

    // Encode imms: unary prefix for pattern length + (ones_count - 1)
    uint32_t imms_val = 0;
    switch (pattern_len) {
        case 32: imms_val = 0x00 | (ones_count); break;  // 0xxxxx
        case 16: imms_val = 0x20 | (ones_count); break;  // 10xxxx  
        case 8:  imms_val = 0x30 | (ones_count); break;  // 110xxx
        case 4:  imms_val = 0x38 | (ones_count); break;  // 1110xx
        case 2:  imms_val = 0x3C | (ones_count); break;  // 11110x
        default: return 0;
    }

    return (imms_val << 16) | rotation;
}

void EMIT_LoadImmediate(struct TranslatorContext *ctx,uint8_t rd,uint32_t imm) {
    EMIT(ctx,mov_immed_u16(rd,(uint16_t)imm,0),
             movk_immed_u16(rd,(uint16_t)(imm>>16),1));
}

/* Pi5 v86: restore original native 96-bit FP converters by linking
 * donor/src/math/96bit.c rather than stubs. Both functions intentionally
 * removed here; the other unsupported functions still emit diagnostics.
 * No change to the original Pi3/Pi4 donor or v85 stable image. */
double my_pow10(int n) { (void)n;NOTE_STUB(10);return 0; }
int my_log10(double x) { (void)x;NOTE_STUB(11);return 0; }
#define ONEARG(n) double n(double x) { (void)x;NOTE_STUB(12);return 0.0; }
ONEARG(acos)
ONEARG(asin)
ONEARG(atan)
ONEARG(atanh)
ONEARG(cos)
ONEARG(cosh)
ONEARG(exp)
ONEARG(exp10)
ONEARG(exp2)
ONEARG(expm1)
ONEARG(log)
ONEARG(log10)
ONEARG(log1p)
ONEARG(log2)
ONEARG(sin)
ONEARG(sinh)
ONEARG(tan)
ONEARG(tanh)
#define TWOARG(n) double n(double x,double y) {(void)x;(void)y;NOTE_STUB(12);return 0.0;}
TWOARG(remquo_dummy)
double remquo(double a,double b,int *q) {
    (void)a;(void)b;(void)q;NOTE_STUB(13);return 0;
}
void sincos(double x,double *s,double *c) {
    (void)x;NOTE_STUB(14);if(s)*s=0;if(c)*c=0;
}

#ifdef PI5_QEMU_HARNESS
void LRU_InvalidateAll(void) { /* QEMU harness does not use cached dispatcher */ }
#endif
