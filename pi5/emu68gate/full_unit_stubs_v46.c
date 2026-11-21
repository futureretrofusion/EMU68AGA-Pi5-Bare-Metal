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
static void unused_path(void) { unsupported_test_calls++; }

void arm_flush_cache(uintptr_t addr,uint32_t n) {(void)addr;(void)n;unused_path();}
void arm_icache_invalidate(uintptr_t addr,uint32_t n) {(void)addr;(void)n;unused_path();}
void cache_invalidate_all(enum CacheType type) { (void)type;unused_path(); }
void disasm_open(void) { unused_path(); }
void disasm_close(void) { unused_path(); }
void disasm_print(uint16_t *src,uint16_t cnt,uint32_t *arm,size_t len,uint32_t *start) {
    (void)src;(void)cnt;(void)arm;(void)len;(void)start;unused_path();
}
void vkprintf_pc(putc_func putc_f,void *data,const char *fmt,va_list args) {
    (void)putc_f;(void)data;(void)fmt;(void)args;unused_path();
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

uint64_t Load96bit(uintptr_t ignored,uintptr_t base) {
    (void)ignored;(void)base;unused_path();return 0;
}
uint64_t Store96bit(uintptr_t value,uintptr_t base) {
    (void)value;(void)base;unused_path();return 0;
}
double my_pow10(int n) { (void)n;unused_path();return 0; }
int my_log10(double x) { (void)x;unused_path();return 0; }
#define ONEARG(n) double n(double x) { (void)x;unused_path();return 0.0; }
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
#define TWOARG(n) double n(double x,double y) {(void)x;(void)y;unused_path();return 0.0;}
TWOARG(remquo_dummy)
double remquo(double a,double b,int *q) {
    (void)a;(void)b;(void)q;unused_path();return 0;
}
void sincos(double x,double *s,double *c) {
    (void)x;unused_path();if(s)*s=0;if(c)*c=0;
}

#ifdef PI5_QEMU_HARNESS
void LRU_InvalidateAll(void) { /* QEMU harness does not use cached dispatcher */ }
#endif
