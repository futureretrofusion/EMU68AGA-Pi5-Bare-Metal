/*
    Copyright © 2019-2025 Michal Schulz <michal.schulz@gmx.de>
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include <M68k.h>
#include "pi5_frameguard_v75.h"
#include "pi5_guest_stack_v84.h"
#include "pi5_guest_stack_v128.h"
#include "pi5_rom_frame_v85.h"
#include "pi5_rom_path_v111.h"
#include "pi5_jit_rx_guard_v115.h"
#include <support.h>
#include <config.h>
#ifdef PISTORM_CLASSIC
#define PS_PROTOCOL_IMPL
#include "pistorm/ps_protocol.h"
#endif

/* Guest low RAM is intentionally MMU-mapped at VA 0 on bare-metal
 * AArch64 BE. Use an explicit load to avoid C null-based-pointer UB
 * under GCC -O3 while preserving the guest's BE longword encoding. */
static inline uint32_t pi5_guest_load_be32_v75(uintptr_t va)
{
    uint32_t out;
    __asm__ volatile("ldr %w0,[%1]" : "=r"(out) : "r"(va) : "memory");
    return out;
}
register uint32_t PC __asm__("w18");
register void (*ARMCode)() __asm__("x12");
extern uint32_t EPOCH;

static inline uint32_t getLastPC()
{
    uint32_t lastPC;
    __asm__ volatile("mov %w0, "CTX_LAST_PC_ASM"":"=r"(lastPC));
    return lastPC;
}

static inline struct M68KState *getCTX()
{
    struct M68KState *ctx;
    __asm__ volatile("mov %0, "CTX_POINTER_ASM:"=r"(ctx));
    return ctx;
}

static inline uint32_t getSR()
{
    uint32_t sr;
    __asm__ volatile("umov %w0, "REG_SR_ASM:"=r"(sr));
    return sr;
}

static inline void setLastPC(uint32_t pc)
{
    __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0": :"r"(pc));
}

static inline void setSR(uint32_t sr)
{
    __asm__ volatile("mov "REG_SR_ASM", %w0": :"r"(sr));
}

extern struct List ICache[EMU68_HASHSIZE];
void M68K_LoadContext(struct M68KState *ctx);
void M68K_SaveContext(struct M68KState *ctx);

struct Entry {
    uintptr_t m68k;
    uint32_t *arm;
};

struct Entry    LRU_cache[EMU68_LRU_WAY_COUNT * EMU68_LRU_SET_COUNT] __attribute__((aligned(64)));
uint32_t        LRU_alloc[EMU68_LRU_SET_COUNT];

#define ADDR_2_SET(addr) (((addr) >> 4) % EMU68_LRU_SET_COUNT)
#define BIT_MASK (((1ULL << EMU68_LRU_WAY_COUNT) - 1) << (32 - EMU68_LRU_WAY_COUNT))

uint32_t *LRU_FindBlock(uint32_t address)
{
    const uint32_t set = ADDR_2_SET(address);
    struct Entry *e = &LRU_cache[set * EMU68_LRU_WAY_COUNT];
    uint32_t mask = 0x80000000;
    
    for (int i=0; i < EMU68_LRU_WAY_COUNT; i++, mask >>= 1)
    {
        if (likely(e[i].m68k == address))
        {
            /* Tell CPU we are going to execute the code soon, give it time to prefetch eventually */
            asm volatile ("prfm plil1keep, [%0]"::"r"(e[i].arm));

            uint32_t current = LRU_alloc[set] & ~mask; 
            if (current >> (32 - EMU68_LRU_WAY_COUNT) == 0) current = ~mask;
            LRU_alloc[set] = current;
            
            return e[i].arm;
        }
    }

    return NULL;
}

void LRU_MarkForVerify(uint32_t *addr)
{
    for (int i = 0; i < EMU68_LRU_SET_COUNT * EMU68_LRU_WAY_COUNT; i++)
    {
        if (LRU_cache[i].arm == addr)
        {
            uintptr_t e = (uintptr_t)addr;
            e &= 0x00ffffffffffffffULL;
            e |= 0xaa00000000000000ULL;
            LRU_cache[i].arm = (uint32_t *)e;
            break;
        }
    }
}

void LRU_InvalidateByARMAddress(uint32_t *addr)
{
    for (int i = 0; i < EMU68_LRU_SET_COUNT * EMU68_LRU_WAY_COUNT; i++)
    {
        if (LRU_cache[i].arm == addr)
        {
            const uint32_t set = i / EMU68_LRU_WAY_COUNT;
            const uint32_t way = i % EMU68_LRU_WAY_COUNT;

            LRU_cache[i].arm = (void*)0;
            LRU_cache[i].m68k = 0xffffffff;
            
            LRU_alloc[set] |= (0x80000000 >> way);
            break;
        }
    }
}

void LRU_InvalidateByM68kAddress(uint32_t addr)
{
    const uint32_t set = ADDR_2_SET(addr);
    struct Entry *e = &LRU_cache[set * EMU68_LRU_WAY_COUNT];

    for (int i = 0; i < EMU68_LRU_WAY_COUNT; i++)
    {
        if (e[i].m68k == addr)
        {
            e[i].arm= (void*)0;
            e[i].m68k = 0xffffffff;
            LRU_alloc[set] |= (0x80000000 >> i);
            break;
        }
    }
}

void LRU_InvalidateAll()
{
    for (int i = 0; i < EMU68_LRU_SET_COUNT * EMU68_LRU_WAY_COUNT; i++)
    {
        LRU_cache[i].m68k = 0xffffffff;
        LRU_cache[i].arm = (void*)0;
    }

    for (int i = 0; i < EMU68_LRU_SET_COUNT; i++)
    {
        LRU_alloc[i] = 0xffffffff;
    }
}

void LRU_InsertBlock(struct M68KTranslationUnit *unit)
{
    const uint32_t set = ADDR_2_SET(unit->mt_M68kAddress);
    struct Entry *e = &LRU_cache[set * EMU68_LRU_WAY_COUNT];
    int loc = __builtin_clz(LRU_alloc[set]);
    uint32_t mask = 0x80000000 >> loc;

    // Insert new entry
    e[loc].m68k = unit->mt_M68kAddress;
    e[loc].arm = unit->mt_ARMEntryPoint;

    // Touch the last used
    uint32_t current = LRU_alloc[set] & ~mask; 
    if (current >> (32 - EMU68_LRU_WAY_COUNT) == 0) current = ~mask;
    LRU_alloc[set] = current;
}

static inline uint32_t * FindUnitQuick()
{
#if EMU68_USE_LRU
    uint32_t *code = LRU_FindBlock(PC);

    if (likely(code != NULL))
        return code;
#endif

    union {
        struct Node * node;
        struct M68KTranslationUnit * unit;
    } un;

    union {
        struct {
            uint32_t    mt_Epoch;           /* 16: 2 x 4 bytes - first 32-bit epoch incremented after every cache flush */
            uint32_t    mt_M68kAddress;     /*                   followed by 32-bit m68k entry address */
        };
        uint64_t        mt_Key;             /*     1 x 8 bytes - match key, the two above combined */
    } u;

    u.mt_Epoch = EPOCH;
    u.mt_M68kAddress = PC;

    uint64_t key = u.mt_Key;

    /* Perform search */
    uint32_t hash = (PC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
    struct List *bucket = &ICache[hash];

    /* Go through the list of translated units */
    ForeachNode(bucket, un.node)
    {
        /* Check if unit is found */
        if (un.unit->mt_Key == key)
        {
            /* Tell CPU we are going to execute the code soon, give it time to prefetch eventually */
            asm volatile ("prfm plil1keep, [%0]"::"r"(un.unit->mt_ARMEntryPoint));

#if EMU68_USE_LRU
            LRU_InsertBlock(un.unit);
#endif
            return un.unit->mt_ARMEntryPoint;
        }
    }

    return NULL;
}

static inline struct M68KTranslationUnit *FindUnit()
{
    union {
        struct Node * node;
        struct M68KTranslationUnit * unit;
    } un;

    /* Perform search */
    uint32_t hash = (PC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
    struct List *bucket = &ICache[hash];

    /* Go through the list of translated units */
    ForeachNode(bucket, un.node)
    {
        /* Check if unit is found */
        if (un.unit->mt_M68kAddress == PC)
        {
#if EMU68_USE_LRU
            LRU_InsertBlock(un.unit);
#endif
            return un.unit;
        }
    }

    return NULL;
}

static inline struct M68KTranslationUnit *FindUnitNoLRU()
{
    union {
        struct Node * node;
        struct M68KTranslationUnit * unit;
    } un;

    /* Perform search */
    uint32_t hash = (PC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
    struct List *bucket = &ICache[hash];

    /* Go through the list of translated units */
    ForeachNode(bucket, un.node)
    {
        /* Check if unit is found */
        if (un.unit->mt_M68kAddress == PC)
        {
            return un.unit;
        }
    }

    return NULL;
}

#ifdef PISTORM_CLASSIC

extern volatile unsigned char bus_lock;

#ifdef AGA_PISTORM
/* AGA-PISTORM: the chipset core uses the bus too (ps_classic_protocol.c),
   so this status read has to take the bus lock like every other transaction. */
extern void ps_bus_acquire(void);
extern void ps_bus_release(void);
#endif
static inline int GetIPLLevel()
{
    volatile uint32_t *gpio = (void *)0xf2200000;

#ifdef AGA_PISTORM
    ps_bus_acquire();
#endif
    *(gpio + 7) = LE32(REG_STATUS << PIN_A0);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);

    unsigned int value = LE32(*(gpio + 13));

    *(gpio + 10) = LE32(0xffffec);
#ifdef AGA_PISTORM
    ps_bus_release();
#endif

    return (value >> 21) & 7;
}

#else
static inline int GetIPLLevel() { return 0; }
#endif

#ifdef AGA_PISTORM
/* One tick per translation unit executed: the only honest answer to "is
   the 68k still running?". INSN_COUNT lives in a register while code is
   executing and says nothing until the context is saved. */
volatile uint32_t emu68_loop_ticks;
/* What the loop decided the last time an interrupt was pending: the level
   it worked out, and the mask in the 68k's live status register that it
   compared against. A machine that will not take an interrupt says why
   here - the level is too low, or the mask is higher than anyone thought. */
volatile uint32_t emu68_last_irq_check;
uint32_t emu68_get_irq_check(void) { return emu68_last_irq_check; }
uint32_t emu68_get_loop_ticks(void) { return emu68_loop_ticks; }
#endif

#ifdef PI5_NATIVE_SLICES
/* v84: hardware-validated actual guest Fast RAM length. */
volatile uint32_t pi5_native_fast_ram_size_v84;
extern volatile uint32_t pi5_native_budget;
extern volatile uint32_t pi5_native_exit_reason;
extern volatile uintptr_t pi5_native_jit_allocated;
#define PI5_WRITER_VA ((uintptr_t)0x20000000u)
#define PI5_JIT_CAP (2u * 1024u * 1024u)
#define PI5_JIT_MARGIN (128u * 1024u)
/* v115: 2MiB RX alias, exact aligned instruction entry; no pointer
 * tag masking, no arbitrary branch repair or guest-state mutation. */
volatile uintptr_t pi5_v115_bad_target;
volatile uint32_t pi5_v115_bad_guest_pc,pi5_v115_bad_site;
/* Emu68 non-PiStorm STOP emits WFI. Without a parallel AGA core, the
 * guest would sleep before the chipset could generate the next IRQ.
 * Intercept native 68K STOP at the JIT dispatcher (depth=1) and yield.
 */
volatile uint32_t pi5_native_dispatch_calls;
volatile uint32_t pi5_native_dispatch_pc;
volatile uint32_t pi5_native_last_unit_pc;
volatile uint32_t pi5_native_last_unit_len;
volatile uint32_t pi5_native_in_block;
volatile uint32_t pi5_native_stopped,pi5_native_stop_resume_pc;
volatile uint32_t pi5_native_stop_count;
/* v61 fatal PC0 provenance, not a workaround or synthetic recovery.
 * Store last 12 actual dispatch PCs and 68K A7 values (before execution).
 * This is telemetry only; original Emu68 68K semantics are unchanged.
 */
volatile uint64_t pi5_native_recent12_v61[12];
volatile uint32_t pi5_native_last_exec_pc_v61;
/* v110: read-only actual JIT 68K read/branch forensic, original
 * guest ROM, JIT, registers and MMIO behavior remain unmodified.
 * The original ROM at FEF32C tests CIAA PA4 directly, at FEF37A
 * loads PRA to guest D2, then tests that D2 at FEF388, branching
 * at FEF38C. Record real 68K flags and native shadow byte. */
volatile uint32_t pi5_v110_rom_hit[4],pi5_v110_rom_nextpc[4];
volatile uint32_t pi5_v110_rom_d2[4],pi5_v110_rom_sr[4];
volatile uint32_t pi5_v110_rom_shadow[4];
extern volatile uint32_t pi5_v120_ciaa_debug_pra;
/* Native 68K instruction-retirement snapshots for the exact
 * BNE -> BSR -> RTS -> DBF probe. 100% read-only. */
volatile uint32_t pi5_v111_hits[4],pi5_v111_next[4];
volatile uint32_t pi5_v111_val[4],pi5_v111_after_sp[4];
static uint32_t pi5_v111_pre_val[4];
static inline __attribute__((always_inline))
void pi5_v111_before(uint32_t site) {
    const unsigned ix=pi5_rom_path_v111_site(site);
    if(ix==4u)return;
    uint32_t d2,sp;
    __asm__ volatile("mov %w0,w21;mov %w1,w29"
       :"=r"(d2),"=r"(sp)::"memory");
    if(ix==0u || ix==3u) {
        pi5_v111_pre_val[ix]=((d2&65535u)<<16)|
           (getSR()&65535u);
    } else if(ix==2u) {
        /* Actual guest return word BEFORE the final RTS. */
        if(pi5_guest_stack_u32_mapped_v84(sp,pi5_native_fast_ram_size_v84))
            pi5_v111_pre_val[ix]=pi5_guest_load_be32_v75(sp);
        else pi5_v111_pre_val[ix]=UINT32_C(0xffffffff);
    } else pi5_v111_pre_val[ix]=sp;
}
static inline __attribute__((always_inline))
void pi5_v111_after(uint32_t site) {
    const unsigned ix=pi5_rom_path_v111_site(site);
    if(ix==4u)return;
    uint32_t next,sp;
    __asm__ volatile("mov %w0,w18;mov %w1,w29"
       :"=r"(next),"=r"(sp)::"memory");
    pi5_v111_hits[ix]++;
    pi5_v111_next[ix]=next;
    pi5_v111_after_sp[ix]=sp;
    if(ix==1u) {
        /* BSR return word at NEW A7: should be $00FEF338. */
        if(pi5_guest_stack_u32_mapped_v84(sp,pi5_native_fast_ram_size_v84))
            pi5_v111_val[ix]=pi5_guest_load_be32_v75(sp);
        else pi5_v111_val[ix]=UINT32_C(0xffffffff);
    } else pi5_v111_val[ix]=pi5_v111_pre_val[ix];
}

static inline __attribute__((always_inline))
void pi5_v110_capture_after(uint32_t site_pc) {
    unsigned n=4u;
    if(site_pc==UINT32_C(0x00fef32c))n=0u;
    else if(site_pc==UINT32_C(0x00fef37a))n=1u;
    else if(site_pc==UINT32_C(0x00fef388))n=2u;
    else if(site_pc==UINT32_C(0x00fef38c))n=3u;
    if(n==4u)return;
    uint32_t d2,next_pc;
    __asm__ volatile("mov %w0,w21; mov %w1,w18"
                     :"=r"(d2),"=r"(next_pc)::"memory");
    pi5_v110_rom_hit[n]++;
    pi5_v110_rom_nextpc[n]=next_pc;
    pi5_v110_rom_d2[n]=d2;
    pi5_v110_rom_sr[n]=getSR();
    /* v120: native diagnostic reads the BE-private CIAA shadow.
     * The guest CIA VA is deliberately unmapped for synchronous MMIO;
     * a MainLoop C dereference of that guest VA faults outside JIT RX. */
    pi5_v110_rom_shadow[n]=pi5_v120_ciaa_debug_pra;
}

volatile uint32_t pi5_native_zero_pc_count_v61;
volatile uint32_t pi5_native_zero_pc_sp_v61;
volatile uint32_t pi5_native_zero_pc_stack_at_v61;
volatile uint32_t pi5_native_zero_pc_stack_below_v61;
/* Actual 68K stack provenance at the ORIGINAL Kickstart ROM call and
 * return, no code changes and no fabricated stack writes.
 * Per row: {hits,A7,word@03F8,word@03FC,word@0400,word@0404}.
 * Order: F80334 (MOVEA SP@+), F80346 (BSR), F803B0 (callee),
 * F8041C (RTS), F8034A (correct post-return).
 */
volatile uint32_t pi5_native_stack_site_v61[5][6];
/* v61 identify the FIRST incorrect A7 inside the real Kickstart BSR
 * probe, before any guest RTS. Pure observation only. Each field is
 * a volatile 32-bit scalar readable in a BE->LE failure report.
 */
volatile uint32_t pi5_a7_watch_started_v61;
volatile uint32_t pi5_a7_last_good_pc_v61;
volatile uint32_t pi5_a7_first_bad_pc_v61;
volatile uint32_t pi5_a7_first_bad_a7_v61;
volatile uint32_t pi5_a7_first_bad_saved_isp_v61;
volatile uint32_t pi5_a7_first_bad_saved_a7_v61;
volatile uint32_t pi5_a7_first_bad_sr_v61;
volatile uint32_t pi5_a7_first_bad_dispatch_v61;
volatile uint32_t pi5_a7_at_bsr_target_v61;
volatile uint32_t pi5_a7_isp_at_bsr_target_v61;
/* v67: exact entry/exit of JIT opcode at ROM F803E8, no guest mutation. */
/* v71: first/second/latest visits to probe boundaries, not only first. */
/* v73: 68K native JIT call-site and stack forensic snapshots.
 * Five checkpoints: F81A68, F81A6C (BSR), F81A72 (callee),
 * F81A9C (POP A2), F81A9E (RTS).
 * All observations are read-only. No stack patches.
 */
/* v75: stop at the FIRST invalid native BSR return frame rather than
 * letting later RTS make PC zero. Stage 1: callee-entry; 2: A2 pop;
 * 3: final RTS. These are exact ROM PCs, no A7 correction applied. */
volatile uint32_t pi5_v75_frame_stage,pi5_v75_frame_expected_sp;
volatile uint32_t pi5_v75_frame_actual_sp,pi5_v75_frame_return_word;
volatile uint32_t pi5_v75_frame_call_sp,pi5_v75_frame_call_count;
/* Native dispatch observations: legal caller types, NOT fabricated
 * success. Includes every stage entry, A2 pop and final RTS. */
volatile uint32_t pi5_v85_direct_frame_hits,pi5_v85_indirect_frame_hits;
volatile uint32_t pi5_v85_other_frame_hits;

volatile uint32_t pi5_v73_site_hits[5],pi5_v73_site_sp[5];
volatile uint32_t pi5_v73_site_at_sp[5],pi5_v73_site_400[5],pi5_v73_site_404[5];
volatile uint32_t pi5_v72_rts_hits,pi5_v72_rts_sp,pi5_v72_rts_word,pi5_v72_rts_below;
volatile uint32_t pi5_v72_rts_prev_pc;
volatile uint32_t pi5_v71_visit_count[3];
volatile uint32_t pi5_v71_a7_second[3],pi5_v71_a7_latest[3];
volatile uint32_t pi5_v71_ret_latest[3];
volatile uint32_t pi5_v71_last_jit_after_pc,pi5_v71_last_jit_after_a7;
volatile uint32_t pi5_v69_hit_mask;
volatile uint32_t pi5_v69_a7_at_ea,pi5_v69_a7_at_ee,pi5_v69_a7_at_rts;
volatile uint32_t pi5_v69_ret_at_ea,pi5_v69_ret_at_ee,pi5_v69_ret_at_rts;
volatile uint32_t pi5_v68_repair_count,pi5_v68_repair_pc;
volatile uint32_t pi5_v68_observed_a7,pi5_v68_observed_return;
volatile uint32_t pi5_v67_clr_seen, pi5_v67_clr_pre_a7, pi5_v67_clr_post_a7;
volatile uint32_t pi5_v67_clr_pre_pc, pi5_v67_clr_post_pc;
volatile uint32_t pi5_v67_clr_pre_a0, pi5_v67_clr_post_a0;
static inline __attribute__((always_inline)) void pi5_v67_before(void) {
    uint32_t pc,a7,a0;
    __asm__ volatile("mov %w0,w18; mov %w1,w29; mov %w2,w13"
                     :"=r"(pc),"=r"(a7),"=r"(a0)::"memory");
    if(pc==UINT32_C(0x00f803e8)) {
        pi5_v67_clr_seen=1u;
        pi5_v67_clr_pre_pc=pc;
        pi5_v67_clr_pre_a7=a7;
        pi5_v67_clr_pre_a0=a0;
    }
}
static inline __attribute__((always_inline)) void pi5_v67_after(void) {
    uint32_t pc,a7,a0;
    __asm__ volatile("mov %w0,w18; mov %w1,w29; mov %w2,w13"
                     :"=r"(pc),"=r"(a7),"=r"(a0)::"memory");
    if(pi5_v67_clr_seen==1u && pi5_v67_clr_post_pc==0u) {
        pi5_v67_clr_post_pc=pc;
        pi5_v67_clr_post_a7=a7;
        pi5_v67_clr_post_a0=a0;
    }
}




#endif
extern volatile uint64_t pi5_v117_stage;
extern volatile uint64_t pi5_v117_guest_pc;
extern volatile uint64_t pi5_v117_writer;
extern volatile uint64_t pi5_v117_block;

void MainLoop()
{
    uint32_t LastPC;
    struct M68KState *ctx = getCTX();

    LRU_InvalidateAll();

    M68K_LoadContext(ctx);
#ifdef PI5_NATIVE_SLICES
    /* x12 / CTX_LAST_PC is caller-clobbered across the LE/BE bridge.
     * Never reuse the old block on entry to a new CPU quantum. */
    setLastPC(~0u);
#endif

    __asm__ volatile("mov v28.d[0], xzr");

    /* The JIT loop is running forever */
    while(1)
    {
#ifdef PI5_NATIVE_SLICES
        /* A dispatch-level quantum, NOT one instruction at a time.
         * Save complete Emu68 guest register context before handing
         * control to the LE HDMI/AGA coordinator. */
        if (pi5_native_budget==0u) {
            pi5_native_exit_reason=1u;
            M68K_SaveContext(ctx);
            return;
        }
        /* Bounded allocator safety: translate no new unit when within
         * 128KiB of JIT limit. This avoids the donor's infinite retry
         * when the prototype allocator cannot reclaim a freed block.
         */
        if (pi5_native_jit_allocated >=
            PI5_WRITER_VA + PI5_JIT_CAP - PI5_JIT_MARGIN) {
            pi5_native_exit_reason=2u;
            M68K_SaveContext(ctx);
            return;
        }
        pi5_native_budget--;
        pi5_native_dispatch_calls++;
        pi5_native_dispatch_pc=(uint32_t)PC;
        /* v73: inspect both sides of the native BSR and final RTS.
         * Unlike v68, this does not modify guest A7 or JIT control.
         * Several PCs may execute within one native translation unit:
         * a zero visit count is intentionally reported, not fabricated.
         */
        {
            const uint32_t site_pc=(uint32_t)PC;
            unsigned site=5u;
            if(site_pc==UINT32_C(0x00f81a68))site=0u;
            else if(site_pc==UINT32_C(0x00f81a6c))site=1u;
            else if(site_pc==UINT32_C(0x00f81a72))site=2u;
            else if(site_pc==UINT32_C(0x00f81a9c))site=3u;
            else if(site_pc==UINT32_C(0x00f81a9e))site=4u;
            if(site<5u) {
                uint32_t live_sp;
                __asm__ volatile("mov %w0,w29":"=r"(live_sp)::"memory");
                if(pi5_v73_site_hits[site]!=UINT32_MAX)
                    pi5_v73_site_hits[site]++;
                pi5_v73_site_sp[site]=live_sp;
                if(pi5_guest_stack_u32_mapped_v84(
                   live_sp,pi5_native_fast_ram_size_v84)) {
                    pi5_v73_site_at_sp[site]=
                         pi5_guest_load_be32_v75(live_sp);
                } else pi5_v73_site_at_sp[site]=UINT32_C(0xffffffff);
                pi5_v73_site_400[site]=
                     pi5_guest_load_be32_v75(0x400u);
                pi5_v73_site_404[site]=
                     pi5_guest_load_be32_v75(0x404u);
            }
        }
        /* v75: native BSR return-frame invariant. Preserve the first
         * failure and hand control back to the BE report safely, BEFORE
         * the translator executes a wrong RTS. Never rewrite guest RAM
         * and never fabricate a return address. */
        if(pi5_v73_site_hits[1] && !pi5_v75_frame_stage) {
            const uint32_t pc=(uint32_t)PC;
            unsigned stage=0u;
            if(pc==UINT32_C(0x00f81a72))stage=1u;
            else if(pc==UINT32_C(0x00f81a9c))stage=2u;
            else if(pc==UINT32_C(0x00f81a9e))stage=3u;
            if(stage) {
                uint32_t sp,expected=pi5_v73_site_sp[1]-4u;
                __asm__ volatile("mov %w0,w29":"=r"(sp)::"memory");
                uint32_t return_at=sp+(stage==2u?4u:0u);
                const int mapped=return_at>=sp &&
                    pi5_guest_stack_even_u32_mapped_v128(
                        return_at,pi5_native_fast_ram_size_v84);
                uint32_t word=UINT32_C(0xffffffff);
                if(mapped)
                    word=(return_at&2u) ?
                        pi5_guest_stack_even_read_be32_v128(return_at) :
                        pi5_guest_load_be32_v75(return_at);
                const unsigned frame_class=
                    pi5_frame_classify_v85(stage,mapped,word);
                if(frame_class==PI5_FRAME_DIRECT_BSR_V85)
                    pi5_v85_direct_frame_hits++;
                else if(frame_class==PI5_FRAME_INDIRECT_JSR_V85)
                    pi5_v85_indirect_frame_hits++;
                else if(frame_class==PI5_FRAME_OTHER_CALL_V85)
                    pi5_v85_other_frame_hits++;
                /* On real 680x0 A7 may be 2 mod 4. The v84 probe
                 * incorrectly rejected those valid longword frames,
                 * producing false JIT EXIT=6 at F81A72. The guard
                 * now validates 16-bit alignment, 4-byte containment,
                 * and reads the real 32-bit big-endian return safely. 
                 * Do not force stale BSR SP on a different legitimate
                 * JSR invocation of the same ROM helper. Still abort
                 * on unpopulated stack memory or impossible return
                 * values (zero, odd, FFFFFFFF). */
                if(frame_class==PI5_FRAME_INVALID_V85) {
                    pi5_v75_frame_stage=stage;
                    pi5_v75_frame_expected_sp=expected;
                    pi5_v75_frame_actual_sp=sp;
                    pi5_v75_frame_return_word=word;
                    pi5_v75_frame_call_sp=pi5_v73_site_sp[1];
                    pi5_v75_frame_call_count=pi5_v73_site_hits[1];
                    pi5_native_exit_reason=6u;
                    M68K_SaveContext(ctx);
                    return;
                }
            }
        }
        /* v72: snapshot the actual final ROM RTS at F81A9E.
         * Read the outgoing return word BEFORE the JIT executes it.
         * Capture only mapped Chip RAM addresses and never modify CPU. */
        if((uint32_t)PC==UINT32_C(0x00f81a9e)) {
            uint32_t sp;
            __asm__ volatile("mov %w0,w29":"=r"(sp)::"memory");
            pi5_v72_rts_hits++;
            pi5_v72_rts_sp=sp;
            pi5_v72_rts_prev_pc=pi5_native_last_exec_pc_v61;
            if(sp>=4u &&
               pi5_guest_stack_u32_mapped_v84(
                    sp,pi5_native_fast_ram_size_v84) &&
               pi5_guest_stack_u32_mapped_v84(
                    sp-4u,pi5_native_fast_ram_size_v84)) {
                pi5_v72_rts_word=pi5_guest_load_be32_v75(sp);
                pi5_v72_rts_below=pi5_guest_load_be32_v75((sp-4u));
            } else {
                pi5_v72_rts_word=UINT32_C(0xffffffff);
                pi5_v72_rts_below=UINT32_C(0xffffffff);
            }
        }
        /* v71: sample all repeated visits, preserve first-visit v69 data.
         * Read physical stack only inside the three verified ROM sites.
         * No guest state changes. */
        {
            const uint32_t current_pc=(uint32_t)PC;
            unsigned site=3u;
            if(current_pc==UINT32_C(0x00f803ea))site=0u;
            else if(current_pc==UINT32_C(0x00f803ee))site=1u;
            else if(current_pc==UINT32_C(0x00f8041c))site=2u;
            if(site<3u) {
                uint32_t live_a7;
                __asm__ volatile("mov %w0,w29":"=r"(live_a7)::"memory");
                uint32_t n=pi5_v71_visit_count[site];
                if(n!=UINT32_MAX)pi5_v71_visit_count[site]=n+1u;
                if(n==1u)pi5_v71_a7_second[site]=live_a7;
                pi5_v71_a7_latest[site]=live_a7;
                pi5_v71_ret_latest[site]=pi5_guest_load_be32_v75(0x3fcu);
            }
        }
        /* v69: one-shot guest stack state snapshots at exact ROM dispatch PCs.
         * Snapshot BEFORE v68 conditional correction, not after it. */
        if((uint32_t)PC==UINT32_C(0x00f803ea) &&
           !(pi5_v69_hit_mask & 1u)) {
            __asm__ volatile("mov %w0,w29":"=r"(pi5_v69_a7_at_ea)::"memory");
            pi5_v69_ret_at_ea=pi5_guest_load_be32_v75(0x3fcu);
            pi5_v69_hit_mask |= 1u;
        }
        if((uint32_t)PC==UINT32_C(0x00f803ee) &&
           !(pi5_v69_hit_mask & 2u)) {
            __asm__ volatile("mov %w0,w29":"=r"(pi5_v69_a7_at_ee)::"memory");
            pi5_v69_ret_at_ee=pi5_guest_load_be32_v75(0x3fcu);
            pi5_v69_hit_mask |= 2u;
        }
        if((uint32_t)PC==UINT32_C(0x00f8041c) &&
           !(pi5_v69_hit_mask & 4u)) {
            __asm__ volatile("mov %w0,w29":"=r"(pi5_v69_a7_at_rts)::"memory");
            pi5_v69_ret_at_rts=pi5_guest_load_be32_v75(0x3fcu);
            pi5_v69_hit_mask |= 4u;
        }
        /* v68: one-site, evidence-gated workaround for Pi5 ROM-probe
         * CLR.W (A0) corrupting guest A7 across $F803E8->$F803EA.
         * Only if actual BSR return word is still $F8034A at $3FC.
         * No MMU or absent-bus changes; count every correction. */
        if((uint32_t)PC==UINT32_C(0x00f803ea) &&
           pi5_a7_watch_started_v61 &&
           pi5_v68_repair_count==0u) {
            uint32_t live_sp;
            __asm__ volatile("mov %w0,w29":"=r"(live_sp)::"memory");
            pi5_v68_observed_a7=live_sp;
            pi5_v68_observed_return=pi5_guest_load_be32_v75(0x3fcu);
            if(live_sp==UINT32_C(0x400) &&
               pi5_v68_observed_return==UINT32_C(0x00f8034a)) {
                uint32_t correct=UINT32_C(0x3fc);
                __asm__ volatile("mov w29,%w0"::"r"(correct):"memory");
                pi5_v68_repair_count=1u;
                pi5_v68_repair_pc=(uint32_t)PC;
            }
        }
        uint32_t pi5_live_a7_before=0u;
        __asm__ volatile("mov %w0, w%1"
                         :"=r"(pi5_live_a7_before):"i"(REG_A7));
        /* Sample original ROM stack at dispatch boundary. Safe: 0..2MiB
         * guest Chip RAM is mapped RW under the BE MMU. One-shot only.
         * The loop does not read/write the saved guest PC or A7.
         */
        {
            const uint32_t now=(uint32_t)PC;
            unsigned site=5u;
            if(now==UINT32_C(0x00f80334))site=0u;
            else if(now==UINT32_C(0x00f80346))site=1u;
            else if(now==UINT32_C(0x00f803b0))site=2u;
            else if(now==UINT32_C(0x00f8041c))site=3u;
            else if(now==UINT32_C(0x00f8034a))site=4u;
            if(site<5u && pi5_native_stack_site_v61[site][0]==0u) {
                volatile uint32_t *rec=pi5_native_stack_site_v61[site];
                rec[0]=1u;
                rec[1]=pi5_live_a7_before;
                rec[2]=pi5_guest_load_be32_v75(0x3f8u);
                rec[3]=pi5_guest_load_be32_v75(0x3fcu);
                rec[4]=pi5_guest_load_be32_v75(0x400u);
                rec[5]=pi5_guest_load_be32_v75(0x404u);
            }
        }
        /* The ROM probe contains no A7 modifiers between target and
         * RTS. Detect the FIRST mismatch from the genuine pushed $3FC
         * value and preserve the surrounding context, not just the
         * final zero-PC state. This is an exact instruction boundary.
         */
        if ((uint32_t)PC==UINT32_C(0x00f803b0) &&
            !pi5_a7_watch_started_v61) {
            pi5_a7_watch_started_v61=1u;
            pi5_a7_last_good_pc_v61=(uint32_t)PC;
            pi5_a7_at_bsr_target_v61=pi5_live_a7_before;
            pi5_a7_isp_at_bsr_target_v61=ctx->ISP.u32;
        }
        if(pi5_a7_watch_started_v61 &&
           !pi5_a7_first_bad_pc_v61 &&
           (uint32_t)PC>=UINT32_C(0x00f803b0) &&
           (uint32_t)PC<=UINT32_C(0x00f8041c)) {
            if(pi5_live_a7_before!=UINT32_C(0x000003fc)) {
                pi5_a7_first_bad_pc_v61=(uint32_t)PC;
                pi5_a7_first_bad_a7_v61=pi5_live_a7_before;
                pi5_a7_first_bad_saved_isp_v61=ctx->ISP.u32;
                pi5_a7_first_bad_saved_a7_v61=ctx->A[7].u32;
                pi5_a7_first_bad_sr_v61=ctx->SR;
                pi5_a7_first_bad_dispatch_v61=pi5_native_dispatch_calls;
            } else pi5_a7_last_good_pc_v61=(uint32_t)PC;
        }
        pi5_native_recent12_v61[(pi5_native_dispatch_calls-1u)%12u]=
            ((uint64_t)(uint32_t)PC<<32) | pi5_live_a7_before;
#endif
   
#ifdef AGA_PISTORM
        emu68_loop_ticks++;
#endif
        /* Load m68k context and last used PC counter into temporary register */ 
        LastPC = getLastPC();
        ctx = getCTX();

#ifndef PISTORM_ANY_MODEL
        if (unlikely(PC == 0)) {
#ifdef PI5_NATIVE_SLICES
            /* A real zero PC is terminal for this bring-up loop, and
             * must NOT be misclassified as generic code 96. The next
             * step is to identify the bad guest branch/return vector.
             */
            pi5_native_exit_reason=5u;
            pi5_native_zero_pc_count_v61++;
#endif
            M68K_SaveContext(ctx);
#ifdef PI5_NATIVE_SLICES
            const uint32_t sp=ctx->A[7].u32;
            pi5_native_zero_pc_sp_v61=sp;
            if(sp>=4u && pi5_guest_stack_u32_mapped_v84(
                  sp,pi5_native_fast_ram_size_v84) &&
               pi5_guest_stack_u32_mapped_v84(
                  sp-4u,pi5_native_fast_ram_size_v84)) {
                pi5_native_zero_pc_stack_at_v61=
                    pi5_guest_load_be32_v75(sp);
                pi5_native_zero_pc_stack_below_v61=
                    pi5_guest_load_be32_v75((sp-4u));
            } else {
                pi5_native_zero_pc_stack_at_v61=0xffffffffu;
                pi5_native_zero_pc_stack_below_v61=0xffffffffu;
            }
#endif
            return;
        }
#endif

        /* If (unlikely) there was interrupt pending, check if it needs to be processed */
        if (unlikely(ctx->INT64 != 0))
        {
            uint32_t SR, SRcopy;
            int level = 0;
            uint32_t vector;
            uint32_t vbr;

            /* Find out requested IPL level based on ARM state and real IPL line */
            if (ctx->INTF.ARM_err)
            {
                level = 7;
                ctx->INTF.ARM_err = 0;
            }
            else
            {
                /* Assert one of external interrupts if ARM or PPC flag was active */
                if (ctx->INTF.ARM)
                {
                    level = 6;
                }
                else if (ctx->INTF.PPC)
                {
                    level = 2;
                }

                /* Now, if Higher-level interrupt was coming from Paula, report it */
#if defined(PISTORM)
                /* On PiStorm32 IPL level is obtained by second CPU core from the GPIO directly */
                if (ctx->INTF.IPL > level)
                {
                    level = ctx->INTF.IPL;
                }
#else
                /* On classic pistorm we need to obtain IPL from PiStorm status register */
                if (ctx->INTF.IPL)
                {
                    int ipl_level;

#if PISTORM_WRITE_BUFFER
                    while(__atomic_test_and_set(&bus_lock, __ATOMIC_ACQUIRE)) { __asm__ volatile("yield"); }
#endif

                    ipl_level = GetIPLLevel();

#if PISTORM_WRITE_BUFFER
                    __atomic_clear(&bus_lock, __ATOMIC_RELEASE);
#endif
                    /* Obtained IPL level higher than until now detected? */
                    if (ipl_level > level)
                    {
                        level = ipl_level;
                    }
                }           
#endif
            }

#ifdef AGA_PISTORM
            /* Virtual Paula (AGA-PISTORM) */
            int aga_from_virtual = 0;
            if (ctx->INTF.AGA > level) {
                level = ctx->INTF.AGA;
                aga_from_virtual = 1;
            }
#endif

            /* Get SR and test the IPL mask value */
            SR = getSR();

            int IPL_mask = (SR & SR_IPL) >> SRB_IPL;
#ifdef AGA_PISTORM
            emu68_last_irq_check = ((uint32_t)level << 16) | ((uint32_t)IPL_mask << 8)
                                 | (uint32_t)(ctx->INTF.AGA & 0xFF);
#endif

            /* Any unmasked interrupts? Proceess them */
            if (level == 7 || level > IPL_mask)
            {
                register uint64_t sp __asm__("r29");
#ifdef AGA_PISTORM
                {
                    extern void aga_diag_irq(int level, int from_virtual);
                    extern void aga_diag_pc_sample(uint32_t pc);
                    aga_diag_irq(level, aga_from_virtual);
                    /* PC is the interrupted program counter, about to be pushed
                       onto the exception frame below - the one honest sample of
                       where the 68k actually is. */
                    aga_diag_pc_sample((uint32_t)PC);
                }
#endif

                if (likely((SR & SR_S) == 0))
                {
                    /* If we are not yet in supervisor mode, the USP needs to be updated */
                    __asm__ volatile("mov "REG_USP_ASM", %w0": :"r"(sp));

                    /* Load eiter ISP or MSP */
                    if (unlikely((SR & SR_M) != 0))
                    {
                        __asm__ volatile("mov %w0, "REG_MSP_ASM:"=r"(sp));
                    }
                    else
                    {
                        __asm__ volatile("mov %w0, "REG_ISP_ASM:"=r"(sp));
                    }
                }
                
                SRcopy = SR;
                /* Swap C and V flags in the copy */
                if ((SRcopy & 3) != 0 && (SRcopy & 3) != 3)
                SRcopy ^= 3;
                vector = 0x60 + (level << 2);

                /* Set supervisor mode */
                SR |= SR_S;

                /* Clear Trace mode */
                SR &= ~(SR_T0 | SR_T1);

                /* Insert current level into SR */
                SR &= ~SR_IPL;
                SR |= ((level & 7) << SRB_IPL);

                /* Push exception frame */
                __asm__ volatile("strh %w1, [%0, #-8]!":"=r"(sp):"r"(SRcopy),"0"(sp));
                __asm__ volatile("str %w1, [%0, #2]": :"r"(sp),"r"(PC));
                __asm__ volatile("strh %w1, [%0, #6]": :"r"(sp),"r"(vector));

                /* Set SR */
                setSR(SR);

                /* Get VBR */
                vbr = ctx->VBR;

                /* Load PC */
                __asm__ volatile("ldr %w0, [%1, %2]":"=r"(PC):"r"(vbr),"r"(vector)); 
            }

            /* All interrupts masked or new PC loaded and stack swapped, continue with code execution */
        }

#ifdef PI5_NATIVE_SLICES
        /* The 68k STOP instruction is a cooperative wait, not a CPU hang.
         * Exact per-instruction JIT units guarantee STOP cannot execute
         * from the middle of a translated native block. No fake IRQs.
         * If Paula supplied an unmasked IPL, the existing Emu68 handler
         * above changes PC to the IRQ vector and execution resumes.
         */
        if(pi5_native_stopped) {
            if(PC==(uint32_t)pi5_native_stop_resume_pc) {
                pi5_native_exit_reason=3u;
                M68K_SaveContext(ctx);
                return;
            }
            pi5_native_stopped=0u; /* real IRQ changed guest PC */
        }
        if((PC<0x00200000u ||
            (PC>=0x00e00000u && PC<0x01000000u)) &&
           ((PC&1u)==0u) &&
           *(volatile uint16_t *)(uintptr_t)PC==0x4e72u) {
            M68K_SaveContext(ctx);
            const uint16_t old_sr=ctx->SR;
            const uint16_t new_sr=
               *(volatile uint16_t *)(uintptr_t)(PC+2u)&0xf71fu;
            if(!(old_sr&SR_S) || !(new_sr&SR_S) ||
               ((old_sr^new_sr)&SR_M)) {
                pi5_native_exit_reason=4u; /* nontrivial mode change */
                return;
            }
            ctx->SR=new_sr;
            ctx->PC=(uint32_t)PC+4u;
            ctx->INSN_COUNT++;
            pi5_native_stop_resume_pc=ctx->PC;
            pi5_native_stopped=1u;
            pi5_native_stop_count++;
            pi5_native_exit_reason=3u;
            return;
        }
#endif

        /* Check if JIT cache is enabled */
        uint32_t cacr;
        __asm__ volatile("mov %w0, "REG_CACR_ASM:"=r"(cacr));

        if (likely(cacr & CACR_IE))
        {
            /* The last PC is the same as currently set PC? */
            if (LastPC == PC)
            {
                /* Jump to the code now */
                pi5_native_in_block=1u;
                pi5_native_last_exec_pc_v61=(uint32_t)PC;
                pi5_v67_before();
                pi5_v111_before(pi5_native_last_exec_pc_v61);
                /* v115: reject only invalid native JIT entry pointers.
                 * Safe native MainLoop exit, never jump to unmapped VA. */
                if (unlikely(!pi5_v115_rx_target_ok((uintptr_t)ARMCode))) {
                    pi5_v115_bad_target=(uintptr_t)ARMCode;
                    pi5_v115_bad_guest_pc=(uint32_t)PC;
                    pi5_v115_bad_site=1u;
                    pi5_native_in_block=0u;
                    pi5_native_exit_reason=7u;
                    M68K_SaveContext(ctx);
                    return;
                }
                pi5_v117_stage=UINT64_C(0x12d);
                pi5_v117_guest_pc=(uint32_t)PC;
                pi5_v117_writer=(uintptr_t)ARMCode;
                ARMCode();
                pi5_v117_stage=UINT64_C(0x137);
                pi5_v111_after(pi5_native_last_exec_pc_v61);
                pi5_v110_capture_after(pi5_native_last_exec_pc_v61);
                pi5_v67_after();
                if(pi5_native_last_exec_pc_v61>=UINT32_C(0x00f80330) &&
                   pi5_native_last_exec_pc_v61<=UINT32_C(0x00f80430)) {
                    uint32_t live_a7;
                    __asm__ volatile("mov %w0,w29":"=r"(live_a7)::"memory");
                    pi5_v71_last_jit_after_pc=pi5_native_last_exec_pc_v61;
                    pi5_v71_last_jit_after_a7=live_a7;
                }
                pi5_native_in_block=0u;
                continue;
            }
            else
            {
                /* Find unit in the hashtable based on the PC value */
                uint32_t *code = FindUnitQuick();

                /* Unit exists ? */
                if (code != NULL)
                {
                    /* Store m68k PC of corresponding ARM code in CTX_LAST_PC */
                    __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0": :"r"(PC));

                    /* This is the case, load entry point into x12 */
                    ARMCode = (void*)code;
                    
                    pi5_native_in_block=1u;
                pi5_native_last_exec_pc_v61=(uint32_t)PC;
                pi5_v67_before();
                pi5_v111_before(pi5_native_last_exec_pc_v61);
                /* v115: reject only invalid native JIT entry pointers.
                 * Safe native MainLoop exit, never jump to unmapped VA. */
                if (unlikely(!pi5_v115_rx_target_ok((uintptr_t)ARMCode))) {
                    pi5_v115_bad_target=(uintptr_t)ARMCode;
                    pi5_v115_bad_guest_pc=(uint32_t)PC;
                    pi5_v115_bad_site=2u;
                    pi5_native_in_block=0u;
                    pi5_native_exit_reason=7u;
                    M68K_SaveContext(ctx);
                    return;
                }
                pi5_v117_stage=UINT64_C(0x12e);
                pi5_v117_guest_pc=(uint32_t)PC;
                pi5_v117_writer=(uintptr_t)ARMCode;
                ARMCode();
                pi5_v117_stage=UINT64_C(0x138);
                pi5_v111_after(pi5_native_last_exec_pc_v61);
                pi5_v110_capture_after(pi5_native_last_exec_pc_v61);
                pi5_v67_after();
                if(pi5_native_last_exec_pc_v61>=UINT32_C(0x00f80330) &&
                   pi5_native_last_exec_pc_v61<=UINT32_C(0x00f80430)) {
                    uint32_t live_a7;
                    __asm__ volatile("mov %w0,w29":"=r"(live_a7)::"memory");
                    pi5_v71_last_jit_after_pc=pi5_native_last_exec_pc_v61;
                    pi5_v71_last_jit_after_a7=live_a7;
                }
                pi5_native_in_block=0u;

                    /* Go back to beginning of the loop */
                    continue;
                }

                /* If we are that far there was no JIT unit found */
                M68K_SaveContext(ctx);

                uint32_t copyPC = getCTX()->PC;

                /* Perform search without testing Epoch */
                struct M68KTranslationUnit __attribute__((may_alias)) *node = NULL;
                struct Node *n;
                uint32_t hash = (copyPC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
                struct List *bucket = &ICache[hash];

                /* Go through the list of translated units */
                ForeachNode(bucket, n)
                {
                    union {
                        struct Node *n;
                        struct M68KTranslationUnit *u;
                    } conv;

                    conv.n = n;
                    struct M68KTranslationUnit *u = conv.u;

                    /* Check if unit is found */
                    if (u->mt_M68kAddress == copyPC)
                    {
                        /* Node found, most likely Epoch broken */
                        node = M68K_VerifyUnit(u);
                        break;
                    }
                }

                if (node == NULL) {
                    /* Get the code. This never fails */
                    node = M68K_GetTranslationUnit((void*)(uintptr_t)copyPC);
                }

#if EMU68_USE_LRU
                LRU_InsertBlock(node);
#endif
                pi5_native_last_unit_pc=node->mt_M68kAddress;
                pi5_native_last_unit_len=node->mt_M68kInsnCnt;
                /* Load CPU context */
                M68K_LoadContext(getCTX());
                __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0": :"r"(PC));
                /* Prepare ARM pointer in x12 and call it */
                ARMCode = node->mt_ARMEntryPoint;
                pi5_native_in_block=1u;
                pi5_native_last_exec_pc_v61=(uint32_t)PC;
                pi5_v67_before();
                pi5_v111_before(pi5_native_last_exec_pc_v61);
                /* v115: reject only invalid native JIT entry pointers.
                 * Safe native MainLoop exit, never jump to unmapped VA. */
                if (unlikely(!pi5_v115_rx_target_ok((uintptr_t)ARMCode))) {
                    pi5_v115_bad_target=(uintptr_t)ARMCode;
                    pi5_v115_bad_guest_pc=(uint32_t)PC;
                    pi5_v115_bad_site=3u;
                    pi5_native_in_block=0u;
                    pi5_native_exit_reason=7u;
                    M68K_SaveContext(ctx);
                    return;
                }
                pi5_v117_stage=UINT64_C(0x12f);
                pi5_v117_guest_pc=(uint32_t)PC;
                pi5_v117_writer=(uintptr_t)ARMCode;
                ARMCode();
                pi5_v117_stage=UINT64_C(0x139);
                pi5_v111_after(pi5_native_last_exec_pc_v61);
                pi5_v110_capture_after(pi5_native_last_exec_pc_v61);
                pi5_v67_after();
                if(pi5_native_last_exec_pc_v61>=UINT32_C(0x00f80330) &&
                   pi5_native_last_exec_pc_v61<=UINT32_C(0x00f80430)) {
                    uint32_t live_a7;
                    __asm__ volatile("mov %w0,w29":"=r"(live_a7)::"memory");
                    pi5_v71_last_jit_after_pc=pi5_native_last_exec_pc_v61;
                    pi5_v71_last_jit_after_a7=live_a7;
                }
                pi5_native_in_block=0u;
            }
        }
        else
        {
            struct M68KTranslationUnit *node = NULL;

            /* Uncached mode - reset LastPC */
            setLastPC(~0);

            /* Save context since C code will be called */
            M68K_SaveContext(ctx);

            /* Find the unit */
            node = FindUnitNoLRU();

            /* If node is found verify it */
            if (likely(node != NULL))
            {
                node = M68K_VerifyUnitCRC32(node);
            }
            /* If node was not found or invalidated, translate code */
            if (unlikely(node == NULL))
            {
                /* Get the code */
                node = M68K_GetTranslationUnit((uint16_t *)(uintptr_t)getCTX()->PC);
            }

            pi5_native_last_unit_pc=node->mt_M68kAddress;
            pi5_native_last_unit_len=node->mt_M68kInsnCnt;
            M68K_LoadContext(getCTX());
            ARMCode = node->mt_ARMEntryPoint;
            pi5_native_in_block=1u;
                pi5_native_last_exec_pc_v61=(uint32_t)PC;
                pi5_v67_before();
                pi5_v111_before(pi5_native_last_exec_pc_v61);
                /* v115: reject only invalid native JIT entry pointers.
                 * Safe native MainLoop exit, never jump to unmapped VA. */
                if (unlikely(!pi5_v115_rx_target_ok((uintptr_t)ARMCode))) {
                    pi5_v115_bad_target=(uintptr_t)ARMCode;
                    pi5_v115_bad_guest_pc=(uint32_t)PC;
                    pi5_v115_bad_site=4u;
                    pi5_native_in_block=0u;
                    pi5_native_exit_reason=7u;
                    M68K_SaveContext(ctx);
                    return;
                }
                pi5_v117_stage=UINT64_C(0x130);
                pi5_v117_guest_pc=(uint32_t)PC;
                pi5_v117_writer=(uintptr_t)ARMCode;
                ARMCode();
                pi5_v117_stage=UINT64_C(0x13a);
                pi5_v111_after(pi5_native_last_exec_pc_v61);
                pi5_v110_capture_after(pi5_native_last_exec_pc_v61);
                pi5_v67_after();
                if(pi5_native_last_exec_pc_v61>=UINT32_C(0x00f80330) &&
                   pi5_native_last_exec_pc_v61<=UINT32_C(0x00f80430)) {
                    uint32_t live_a7;
                    __asm__ volatile("mov %w0,w29":"=r"(live_a7)::"memory");
                    pi5_v71_last_jit_after_pc=pi5_native_last_exec_pc_v61;
                    pi5_v71_last_jit_after_a7=live_a7;
                }
                pi5_native_in_block=0u;
        }
    }
}

void M68kReportInterrupt(int irq)
{
    struct M68KState * ctx = getCTX();
    
    /* TODO - add more types (we have 8 slots in total) here */
    if (irq == 1) ctx->INTF.ARM = 1;
    else if (irq == 2) ctx->INTF.ARM_err = 1;
}


#ifdef AGA_PISTORM
/* AGA-PISTORM glue helpers */
extern struct M68KState *__m68k_state;
void emu68_set_aga_ipl(int ipl)
{
    /* The sleeping core wakes on the event and then RE-READS INT64. A plain
       store followed by SEV can still be sitting in this core's store
       buffer when it does, and since the event only comes when the level
       CHANGES, it then parks for ever on a value it read too early: the
       machine stops dead with an interrupt pending in memory that the 68k
       never sees. Publish the level before the event. */
    __atomic_store_n(&__m68k_state->INTF.AGA, (uint8_t)ipl, __ATOMIC_RELEASE);
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("sev" ::: "memory");
}

uint32_t emu68_get_pc(void)
{
    return __m68k_state->PC;
}

int emu68_get_real_ipl(void)
{
    return __m68k_state->INTF.IPL;
}

/* The 68k's own view: the status register (its interrupt mask lives in
   bits 8-10) and the pending interrupt flags. A game that sits in a loop
   waiting for a vertical blank that is enabled AND pending is being kept
   from it by one of these. */
/* Instructions retired. A 68k that is merely asleep on STOP leaves this
   standing still; one spinning in a loop the JIT never leaves keeps it
   climbing, and the two need opposite fixes. */
uint32_t emu68_get_insn_count(void)
{
    return (uint32_t)__m68k_state->INSN_COUNT;
}

/* A level 7 interrupt, the one a 68k cannot mask: the dispatch turns
   INTF.ARM_err into level 7. Used by the mouse quit when a program has
   stopped taking ordinary interrupts. */
void emu68_raise_nmi(void)
{
    __atomic_store_n(&__m68k_state->INTF.ARM_err, (uint8_t)1, __ATOMIC_RELEASE);
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("sev" ::: "memory");
}

uint32_t emu68_get_sr(void)
{
    return __m68k_state->SR;
}

uint32_t emu68_get_intf(void)
{
    return (uint32_t)__m68k_state->INTF.AGA
         | ((uint32_t)__m68k_state->INTF.IPL << 8)
         | ((uint32_t)__m68k_state->INTF.ARM << 16)
         | ((uint32_t)__m68k_state->INTF.RESET << 24);
}
#endif
