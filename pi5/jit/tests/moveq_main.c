/* SPDX-License-Identifier: MIT
 * Targeted test of REAL Emu68 EMIT_moveq translator (patched AGA 1.119).
 * Uses a test-only stub for SR liveness and cache read.
 * End-to-end 68K CPU state and flag propagation are NOT under test.
 */
#include <stdint.h>
#include <stddef.h>
#include "M68k.h"
#include "RegisterAllocator.h"
#include "cache.h"
#include "jit_sync.h"

static long call(long n,long a,long b,long c,long d,long e,long f) {
    register long x0 asm("x0")=a; register long x1 asm("x1")=b;
    register long x2 asm("x2")=c; register long x3 asm("x3")=d;
    register long x4 asm("x4")=e; register long x5 asm("x5")=f;
    register long x8 asm("x8")=n;
    __asm__ volatile("svc #0":"+r"(x0):"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5),"r"(x8):"memory","cc");
    return x0;
}
static void say(const char *str,size_t n) { (void)call(64,1,(long)(uintptr_t)str,(long)n,0,0,0); }
#define SAY(x) say(x,sizeof(x)-1u)
uint8_t M68K_GetSRMask(uint16_t *pc) { (void)pc; return 0; }
uint16_t cache_read_16(enum CacheType cache,uint32_t addr) {
    (void)cache;
    return *(volatile uint16_t *)(uintptr_t)addr;
}
uint8_t RA_MapM68kRegisterForWrite(struct TranslatorContext *ctx,uint8_t r) {
    (void)ctx;
    static const uint8_t regs[8]={19,20,21,22,23,24,25,26};
    return regs[r & 7u];
}
void EMIT_AdvancePC(struct TranslatorContext *ctx,uint8_t off) { (void)ctx; (void)off; }
void EMIT_FlushPC(struct TranslatorContext *ctx) { (void)ctx; }
void EMIT_InjectDebugString(struct TranslatorContext *ctx,const char *fmt,...) { (void)ctx; (void)fmt; }
void EMIT_Exception(struct TranslatorContext *ctx,uint16_t vector,uint8_t fmt,...) {
    (void)ctx;(void)vector;(void)fmt;
}
uint8_t RA_ModifyCC(struct TranslatorContext *ctx) { (void)ctx;return 0; }
void kprintf(const char *fmt,...) { (void)fmt; }
/* Dead SR-mask branch still needs these link symbols. Not called by this test. */
uint8_t RA_AllocARMRegister(struct TranslatorContext *ctx) { (void)ctx; return 0; }
void RA_FreeARMRegister(struct TranslatorContext *ctx,uint8_t reg) { (void)ctx; (void)reg; }

extern uint32_t EMIT_moveq(struct TranslatorContext *ctx);
extern int pi5_run_moveq_d0(void *fn);

static int check_moveq(uint16_t opcode,int expected,unsigned idx) {
    /* QEMU user BE executable memory: 68K opcode is hosted in low address. */
    static volatile uint16_t insn;
    insn=opcode;
    long page=call(222,0,4096,3,0x22,-1,0);
    if(page<0 && page>=-4095) return 20 + (int)idx;
    uint32_t *out=(uint32_t *)(uintptr_t)page;
    struct TranslatorContext ctx={0};
    ctx.tc_M68kCodePtr=(uint16_t *)(uintptr_t)&insn;
    ctx.tc_M68kCodeStart=(uint16_t *)(uintptr_t)&insn;
    ctx.tc_CodePtr=out;
    ctx.tc_CodeStart=out;
    ctx.tc_CodeEnd=out+128;
    if(EMIT_moveq(&ctx)!=1u || ctx.tc_M68kCodePtr!=(uint16_t *)(uintptr_t)&insn+1)
        return 30+(int)idx;
    if(ctx.tc_CodePtr<=out || ctx.tc_CodePtr>=out+128) return 40+(int)idx;
    /* ARM64 RET appended by test; actual EMIT_moveq only emits instruction body. */
    *ctx.tc_CodePtr++ = bx_lr();
    if(pi5_jit_sync_code(out,(size_t)(ctx.tc_CodePtr-out)*4u)) return 50+(int)idx;
    if(call(226,page,4096,5,0,0,0)) return 60+(int)idx;
    int got=pi5_run_moveq_d0((void *)(uintptr_t)page);
    (void)call(215,page,4096,0,0,0,0);
    return got==expected?0:70+(int)idx;
}
int pi5_moveq_test_main(void) {
    int ret;
    ret=check_moveq(0x7005u,5,1u);
    if(ret) {SAY("FAIL: MOVEQ #5,D0\n");return ret;}
    ret=check_moveq(0x70ffu,-1,2u);
    if(ret) {SAY("FAIL: MOVEQ #-1,D0\n");return ret;}
    ret=check_moveq(0x7000u,0,3u);
    if(ret) {SAY("FAIL: MOVEQ #0,D0\n");return ret;}
    SAY("PASS: real Emu68 EMIT_moveq translated and executed 3 opcodes (flags stubbed)\n");
    return 0;
}
