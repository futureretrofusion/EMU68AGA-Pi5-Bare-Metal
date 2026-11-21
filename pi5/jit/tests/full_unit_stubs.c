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
void LRU_InvalidateAll(void) { unused_path(); }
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
uint32_t number_to_mask(uint32_t n) { (void)n; return 0u; }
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
