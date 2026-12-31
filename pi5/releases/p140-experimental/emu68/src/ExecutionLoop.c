/*
    Copyright © 2019-2025 Michal Schulz <michal.schulz@gmx.de>
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include <M68k.h>
#include <support.h>
#include <config.h>
#include <arm_neon.h>

#include "disasm.h"
#include "RegisterMapping.h"
#ifdef STORMAGA
#include "mmu.h"
#endif
#ifdef STORMAGA
#include "frf_pi5_guest_trace_p25.h"
#endif
#ifdef STORMAGA
#include "frf_stormaga_irq_live_v23.h"
#endif
#include "globals.h"

#ifdef PISTORM_CLASSIC
#define PS_PROTOCOL_IMPL
#include "pistorm/ps_protocol.h"
#include "ps_bus_lock.h"
#endif

register uint64_t (*ARMCode)() __asm__("x12");
#ifdef STORMAGA
/* P21 host-visible counters, sampled at genuine native JIT block boundaries.
 * This is instrumentation only: original Emu68 JIT translator is unchanged. */
volatile frf_trace_p25_t frf_guest_trace_p25={0};
volatile uint32_t frf_p25_exceptions=0;
volatile uint32_t frf_p25_ex_vector_address=0;
volatile uint32_t frf_p25_ex_guest_pc=0;
volatile uint32_t frf_p25_ex_handler=0;
volatile uint32_t frf_guest_pc_boundary_v21=0;
volatile uint32_t frf_cpu_block_sample_seq_v21=0;
/* P66 CPU0-only JIT-boundary materialized guest state, written at the
 * same execution points as frf_guest_pc_boundary_v21. It is NOT the
 * faulting PC if a native translated block never returns. */
volatile uint32_t frf_guest_sr_boundary_p66=0;
volatile uint64_t frf_cpu0_dispatch_ticks_p66=0;
volatile uint64_t frf_guest_int64_boundary_p66=0;
volatile uint32_t p68_guest_opcode[4],p68_guest_regs[8],p68_guest_probe_pc;
volatile uint32_t p68_guest_probe_valid,p68_guest_probe_pa;
extern unsigned p67_native_trace;

volatile uint32_t frf_irq_entry_seq_v21=0;
volatile uint32_t frf_irq_last_level_v21=0;
volatile uint32_t frf_irq_last_sr_v21=0;
/* P22: count actual CPU-accepted IRQ levels, not IRQ request assertions. */
volatile uint32_t frf_irq_level2_v22=0;
volatile uint32_t frf_irq_level3_v22=0;
volatile uint32_t frf_irq_level6_v22=0;
volatile uint32_t frf_irq_last_pc_v22=0;
volatile uint32_t frf_irq_last_mask_v22=0;
/* Counts how often old scanline-IPL mirror diverged from authoritative AGA
 * IPL during a real CPU interrupt check (the P22 hardware failure mode). */
volatile uint32_t frf_ipl_stale_high_v23=0;
volatile uint32_t frf_ipl_stale_low_v23=0;
extern unsigned stormaga_live_ipl_v23(void);
#endif

extern void M68K_RaiseTraceException(uint32_t address);
extern void M68K_RaiseUnalignedPCException(void);


#if 0
static inline uint32_t getLastPC()
{
    uint32_t lastPC;
    __asm__ volatile("mov %w0, "CTX_LAST_PC_ASM"":"=r"(lastPC));
    return lastPC;
}
#endif

static inline struct M68KState *getCTX()
{
    struct M68KState *ctx;
    __asm__ volatile("mov %0, "CTX_POINTER_ASM:"=r"(ctx));
    return ctx;
}

static inline void setCTX(struct M68KState *ctx)
{
    __asm__ volatile("mov "CTX_POINTER_ASM",%0"::"r"(ctx));
}

static inline void setLastPC(uint32_t pc)
{
    __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0": :"r"(pc));
}

extern struct List ICache[EMU68_HASHSIZE];
extern struct M68KState *__m68k_state;

/* Chipset interrupt shadows, maintained in aarch64/vectors.c */
extern struct INT_shadow {
    uint16_t INTENA;
    uint16_t INTREQ;
    uint8_t  ARMPending;
} INT_shadow;
//void M68K_LoadContext(struct M68KState *ctx);
//void M68K_SaveContext(struct M68KState *ctx);
void M68K_PrintContext(struct M68KState *ctx);

void M68K_LoadContext(struct M68KState *ctx)
{
    setCTX(ctx);

    uint32x4_t tmp = vdupq_n_u32(0);
    tmp = vsetq_lane_u32(ctx->CACR, tmp, 0);
    tmp = vsetq_lane_u32(ctx->USP.u32, tmp, 1);
    tmp = vsetq_lane_u32(ctx->ISP.u32, tmp, 2);
    tmp = vsetq_lane_u32(ctx->MSP.u32, tmp, 3);
    reserved_reg_q21 = vreinterpretq_u64_u32(tmp);

    reserved_reg_q20 = vsetq_lane_u64(ctx->INSN_COUNT, reserved_reg_q20, 0);

    reserved_reg_q19 = vreinterpretq_u64_u32(vsetq_lane_u32(ctx->FPSR, vreinterpretq_u32_u64(reserved_reg_q19), 0));
    reserved_reg_q19 = vreinterpretq_u64_u32(vsetq_lane_u32(ctx->FPIAR, vreinterpretq_u32_u64(reserved_reg_q19), 1));
    reserved_reg_q19 = vreinterpretq_u64_u16(vsetq_lane_u16(ctx->FPCR, vreinterpretq_u16_u64(reserved_reg_q19), 4));
    reserved_reg_q19 = vreinterpretq_u64_u16(vsetq_lane_u16(swapVC(ctx->SR), vreinterpretq_u16_u64(reserved_reg_q19), 5));

    PC = ctx->PC;

    D0 = ctx->D[0].u32; D1 = ctx->D[1].u32;
    D2 = ctx->D[2].u32; D3 = ctx->D[3].u32;
    D4 = ctx->D[4].u32; D5 = ctx->D[5].u32;
    D6 = ctx->D[6].u32; D7 = ctx->D[7].u32;

    A0 = ctx->A[0].u32; A1 = ctx->A[1].u32;
    A2 = ctx->A[2].u32; A3 = ctx->A[3].u32;
    A4 = ctx->A[4].u32; A5 = ctx->A[5].u32;
    A6 = ctx->A[6].u32; A7 = ctx->A[7].u32;

    FP0 = ctx->FP[0].d; FP1 = ctx->FP[1].d;
    FP2 = ctx->FP[2].d; FP3 = ctx->FP[3].d;
    FP4 = ctx->FP[4].d; FP5 = ctx->FP[5].d;
    FP6 = ctx->FP[6].d; FP7 = ctx->FP[7].d;

    if (ctx->SR & SR_S) {
        if (ctx->SR & SR_M) {
            A7 = ctx->MSP.u32;
        } else {
            A7 = ctx->ISP.u32;
        }
    } else {
        A7 = ctx->USP.u32;
    }
}

void M68K_SaveContext(struct M68KState *ctx)
{
    ctx->CACR = vgetq_lane_u32(vreinterpretq_u32_u64(reserved_reg_q21), 0);
    ctx->INSN_COUNT = vgetq_lane_u64(reserved_reg_q20, 0);
    ctx->FPSR = vgetq_lane_u32(vreinterpretq_u32_u64(reserved_reg_q19), 0);
    ctx->FPIAR = vgetq_lane_u32(vreinterpretq_u32_u64(reserved_reg_q19), 1);
    ctx->FPCR = vgetq_lane_u16(vreinterpretq_u16_u64(reserved_reg_q19), 4);
    ctx->SR = swapVC(vgetq_lane_u16(vreinterpretq_u16_u64(reserved_reg_q19), 5));
    
    ctx->PC = PC;

    ctx->D[0].u32 = D0; ctx->D[1].u32 = D1;
    ctx->D[2].u32 = D2; ctx->D[3].u32 = D3;
    ctx->D[4].u32 = D4; ctx->D[5].u32 = D5;
    ctx->D[6].u32 = D6; ctx->D[7].u32 = D7;

    ctx->A[0].u32 = A0; ctx->A[1].u32 = A1;
    ctx->A[2].u32 = A2; ctx->A[3].u32 = A3;
    ctx->A[4].u32 = A4; ctx->A[5].u32 = A5;
    ctx->A[6].u32 = A6; ctx->A[7].u32 = A7;

    ctx->FP[0].d = FP0; ctx->FP[1].d = FP1;
    ctx->FP[2].d = FP2; ctx->FP[3].d = FP3;
    ctx->FP[4].d = FP4; ctx->FP[5].d = FP5;
    ctx->FP[6].d = FP6; ctx->FP[7].d = FP7;

    if (ctx->SR & SR_S) {
        if (ctx->SR & SR_M) {
            ctx->MSP.u32 = A7;
            ctx->ISP.u32 = vgetq_lane_u32(vreinterpretq_u32_u64(reserved_reg_q21), 2);
        } else {
            ctx->ISP.u32 = A7;
            ctx->MSP.u32 = vgetq_lane_u32(vreinterpretq_u32_u64(reserved_reg_q21), 3);
        }
        ctx->USP.u32 = vgetq_lane_u32(vreinterpretq_u32_u64(reserved_reg_q21), 1);
    } else {
        ctx->USP.u32 = A7;
        ctx->ISP.u32 = vgetq_lane_u32(vreinterpretq_u32_u64(reserved_reg_q21), 2);
        ctx->MSP.u32 = vgetq_lane_u32(vreinterpretq_u32_u64(reserved_reg_q21), 3);
    }
} 

struct Entry {
    uintptr_t m68k;
    uint32_t *arm;
};

struct LRU {
    uint64_t        alloc[EMU68_LRU_SET_COUNT];
    struct Entry    cache[EMU68_LRU_WAY_COUNT * EMU68_LRU_SET_COUNT];
} __attribute__((aligned(64)));

static struct LRU LRU;

extern struct M68KState *__m68k_state;

/* Moving exits (AGA-STORM, EMIT_MovingJump in the translator): RTS, JSR (An) and the like look their next unit up in
   ctx->JIT_JC. All entries belong to one JIT_EPOCH. Only x0-x11 are free in this file, so no memset. */
static inline void JumpCacheAdd(struct M68KState *ctx, uintptr_t code)
{
    if (unlikely(ctx->JIT_JC_EPOCH != ctx->JIT_EPOCH))
    {
        uint64_t *p = &ctx->JIT_JC[0].jc_PC, *end = p + 2 * (1 << JIT_JC_BITS);

        do {                                    /* odd, so no PC is equal to it */
            __asm__ volatile("stp %1, %1, [%0], #16" : "+r"(p) : "r"(~0ULL) : "memory");
        } while (p != end);
        ctx->JIT_JC_EPOCH = ctx->JIT_EPOCH;
    }

    const uint32_t i = JIT_JC_INDEX((uint32_t)PC);

    ctx->JIT_JC[i].jc_PC = (uint32_t)PC;
    ctx->JIT_JC[i].jc_Entry = code;
}
/* every link between units is off */
static inline void JumpCacheDrop(void) { __m68k_state->JIT_EPOCH++; }

static_assert((EMU68_LRU_SET_COUNT * sizeof(uint64_t)) % 64 == 0,
              "cache[] must land on its own cache line");
static_assert((EMU68_LRU_WAY_COUNT * sizeof(struct Entry)) % 64 == 0,
              "each set must fit in whole cache lines");

#define ADDR_2_SET(addr) (((addr) >> 2) % EMU68_LRU_SET_COUNT)
#define ALLOC_MASK (((1ULL << EMU68_LRU_WAY_COUNT) - 1) << (sizeof(LRU.alloc[0]) * 8 - EMU68_LRU_WAY_COUNT))
#define ALLOC_TOP_BIT (1ULL << (sizeof(LRU.alloc[0]) * 8 - 1))

/*
    Get the chain slot from the value left in x12 by a chained exit. Only slots of code
    residing in the JIT cache can be linked.
*/
static inline HostChainSlot *GetChainSlot(uintptr_t addr)
{
    const uintptr_t exec_bit = 0x0000001000000000ULL;
    const uintptr_t offset = addr - ((uintptr_t)globals.m68k_jit_virt_base | exec_bit);

    if (offset < __m68k_state->JIT_CACHE_TOTAL)
        return (HostChainSlot *)(addr & ~exec_bit);

    return NULL;
}

static uint32_t* LRU_FindBlock(struct LRU *lru, uint32_t address)
{
    const uint32_t set = ADDR_2_SET(address);
    struct Entry *e = &lru->cache[set * EMU68_LRU_WAY_COUNT];
    uint64_t mask = ALLOC_TOP_BIT;
    
    for (int i=0; i < EMU68_LRU_WAY_COUNT; i++, mask >>= 1)
    {
        if (likely(e[i].m68k == address))
        {
            /* Tell CPU we are going to execute the code soon, give it time to prefetch eventually */
            asm volatile ("prfm plil1keep, [%0]"::"r"(e[i].arm));

            uint64_t current = lru->alloc[set] & ~mask; 
            if ((current & ALLOC_MASK) == 0) current = ~mask;
            lru->alloc[set] = current;
            
            return e[i].arm;
        }
    }

    return NULL;
}

void LRU_InvalidateByARMAddress(uint32_t *addr)
{
    for (int i = 0; i < EMU68_LRU_SET_COUNT * EMU68_LRU_WAY_COUNT; i++)
    {
        if (LRU.cache[i].arm == addr)
        {
            const uint32_t set = i / EMU68_LRU_WAY_COUNT;
            const uint32_t way = i % EMU68_LRU_WAY_COUNT;

            LRU.cache[i].arm = (void*)-1;
            LRU.cache[i].m68k = -1;
            
            LRU.alloc[set] |= (ALLOC_TOP_BIT >> way);
//            break;
        }
    }
}

void LRU_InvalidateByM68kAddress(uint32_t addr)
{
    const uint32_t set = ADDR_2_SET(addr);
    struct Entry *e = &LRU.cache[set * EMU68_LRU_WAY_COUNT];

    for (int i = 0; i < EMU68_LRU_WAY_COUNT; i++)
    {
        if (e[i].m68k == addr)
        {
            e[i].arm= (void*)-1;
            e[i].m68k = -1;
            LRU.alloc[set] |= (ALLOC_TOP_BIT >> i);
//            break;
        }
    }
}

void LRU_InvalidateAll()
{
    if (__m68k_state) JumpCacheDrop();
    for (int i = 0; i < EMU68_LRU_SET_COUNT * EMU68_LRU_WAY_COUNT; i++)
    {
        LRU.cache[i].m68k = -1;
        LRU.cache[i].arm = (void*)-1;
    }

    for (int i = 0; i < EMU68_LRU_SET_COUNT; i++)
    {
        LRU.alloc[i] = -1;
    }
}

void LRU_InsertBlock(struct LRU *lru, struct M68KTranslationUnit *unit)
{
    const uint32_t set = ADDR_2_SET(unit->mt_M68kAddress);
    struct Entry *e = &lru->cache[set * EMU68_LRU_WAY_COUNT];
    int loc = __builtin_clzl(lru->alloc[set]);
    uint64_t mask = ALLOC_TOP_BIT >> loc;

    // Insert new entry
    e[loc].m68k = unit->mt_M68kAddress;
    e[loc].arm = unit->mt_HostEntryPoint;

    // Touch the last used
    uint64_t current = lru->alloc[set] & ~mask; 
    if ((current & ALLOC_MASK) == 0) current = ~mask;
    lru->alloc[set] = current;
}

static uint32_t* FindUnitQuick(struct LRU *lru, struct List *icache, struct M68KState *ctx)
{
    struct M68KTranslationUnit *candidateUnit = NULL;

#if EMU68_USE_LRU
    uint32_t *code = LRU_FindBlock(lru, PC);

    if (likely(code != NULL)) {
        return code;
    }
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

    u.mt_Epoch = JIT_EPOCH_UNITS(ctx->JIT_EPOCH);
    u.mt_M68kAddress = PC;

    uint64_t key = u.mt_Key;

    /* Perform search */
    uint32_t hash = (PC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
    struct List *bucket = &icache[hash];

    /* Go through the list of translated units */
    ForeachNode(bucket, un.node)
    {
        /* Check if unit is found */
        if (un.unit->mt_Key == key)
        {
            /* Tell CPU we are going to execute the code soon, give it time to prefetch eventually */
            asm volatile ("prfm plil1keep, [%0]"::"r"(un.unit->mt_HostEntryPoint));

            /* Node was found and it was not the first one in the bucket, move it to the top now */
            if (bucket->lh_Head.ln_Next != un.node) {
                REMOVE(un.node);
                ADDHEAD(bucket, un.node);
            }

#if EMU68_USE_LRU
            LRU_InsertBlock(lru, un.unit);
#endif
            return (void*)un.unit->mt_HostEntryPoint;
        } else if (un.unit->mt_M68kAddress == u.mt_M68kAddress) {
            /* 
                The code from current epoch was not found, but there is a code with right entry point 
                from previous epoch. Remember it for later.
            */
            candidateUnit = un.unit;
        }
    }

    /* No suitable translation was found, but there is a candidate with wrong EPOCH. Verify it now. */
    M68K_SaveContext(ctx);

    if (candidateUnit != NULL) {
        candidateUnit = M68K_VerifyUnit(candidateUnit);

        /* 
            If the unit is still there after verification, it was valid and has now updated EPOCH.
            Insert it into LRU and return ARM entry point.
        */
        if (candidateUnit != NULL) {
            /* Prefetch first, during prefetch we will insert the entry into LRU */
            asm volatile ("prfm plil1keep, [%0]"::"r"(candidateUnit->mt_HostEntryPoint));
            LRU_InsertBlock(lru, candidateUnit);
            M68K_LoadContext(ctx);
            return candidateUnit->mt_HostEntryPoint;
        }
    }

    /* Nothing found. Save context and fall back to new translation then. */
    return NULL;
}

static inline struct M68KTranslationUnit *FindUnitNoLRU(struct List *icache)
{
    union {
        struct Node * node;
        struct M68KTranslationUnit * unit;
    } un;

    /* Perform search */
    uint32_t hash = (PC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
    struct List *bucket = &icache[hash];

    /* Go through the list of translated units */
    ForeachNode(bucket, un.node)
    {
        /* Check if unit is found */
        if (un.unit->mt_M68kAddress == PC)
        {
            /* Tell CPU we are going to execute the code soon, give it time to prefetch eventually */
            asm volatile ("prfm plil1keep, [%0]"::"r"(un.unit->mt_HostEntryPoint));

            /* Node was found and it was not the first one in the bucket, move it to the top now */
            if (bucket->lh_Head.ln_Next != un.node) {
                REMOVE(un.node);
                ADDHEAD(bucket, un.node);
            }

            return un.unit;
        }
    }

    return NULL;
}

#ifdef PISTORM_CLASSIC

extern volatile unsigned char bus_lock;

static inline int GetIPLLevel()
{
    volatile uint32_t *gpio = (void *)0xf2200000;

    *(gpio + 7) = LE32(REG_STATUS << PIN_A0);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);

    unsigned int value = LE32(*(gpio + 13));

    *(gpio + 10) = LE32(0xffffec);

    return (value >> 21) & 7;
}

#else
static inline int GetIPLLevel() { return 0; }
#endif

void ProcessIRQ(struct M68KState *ctx)
{
    uint32_t SR, SRcopy;
    int level = 0;
    uint32_t vector;
    uint32_t vbr;

#ifdef BCM2712
    if (unlikely(ctx->INTF.RESET))
    {
        ARMCode = 0;
        return;
    }
#endif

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
#ifdef PISTORM_ANY_MODEL
            /*
                PPC requests are shown to exec as PORTS (INTREQR bit 3, vectors.c), so
                level 2 is raised only while INTEN and PORTS are enabled, as the chipset
                would. The request stays latched in INTF.PPC and is delivered after
                Enable(). The flag is set by the PPC core, so the gate is checked here
                rather than when it is set.
            */
#ifdef STORMAGA
            /* our chipset's own INTENA, whatever width it was written with */
            extern uint16_t stormaga_intena_p136(void);
            if ((stormaga_intena_p136() & 0x4008) == 0x4008)
#else
            if ((INT_shadow.INTENA & 0x4008) == 0x4008)
#endif
                level = 2;
#else
            level = 2;
#endif
        }

        /* Now, if Higher-level interrupt was coming from Paula, report it */
#ifdef STORMAGA
        /* P23: CPU0 must use current AGA-resolved level, NOT the stale
         * 64us scanline mirror. The real chipset ipl_changed callback
         * publishes every assert/deassert synchronously after INTREQ,
         * INTENA and CIA IRQ updates. Other native PiStorm builds keep
         * the original ctx->INTF.IPL logic. */
        {
            const unsigned live=stormaga_live_ipl_v23();
            const unsigned cached=__atomic_load_n(&ctx->INTF.IPL,
                                                 __ATOMIC_RELAXED);
            if(cached>live)frf_ipl_stale_high_v23++;
            else if(cached<live)frf_ipl_stale_low_v23++;
            level=(int)frf_stormaga_irq_choose_v23((unsigned)level,live);
        }
#elif defined(PISTORM)
        if (ctx->INTF.IPL > level)
        {
            level = ctx->INTF.IPL;
        }
#else
        /* On classic pistorm we need to obtain IPL from PiStorm status register */
        if (ctx->INTF.IPL)
        {
            int ipl_level;

#ifdef PISTORM_CLASSIC
            /*
                The status register read is a bus access. With the PPC enabled, serialise
                it with the PPC core first (ps_bus), then with the write buffer core
                (bus_lock). This order matters: the PPC core waits for the write buffer
                to drain while holding ps_bus, so bus_lock must never be held while
                waiting for ps_bus.
            */
            if (unlikely(globals.ppc_enable))
                ps_bus_lock();
#endif
#if PISTORM_WRITE_BUFFER
            while(__atomic_test_and_set(&bus_lock, __ATOMIC_ACQUIRE)) { __asm__ volatile("yield"); }
#endif

            ipl_level = GetIPLLevel();

#if PISTORM_WRITE_BUFFER
            __atomic_clear(&bus_lock, __ATOMIC_RELEASE);
#endif
#ifdef PISTORM_CLASSIC
            if (unlikely(globals.ppc_enable))
                ps_bus_unlock();
#endif

            /* Obtained IPL level higher than until now detected? */
            if (ipl_level > level)
            {
                level = ipl_level;
            }
        }           
#endif
    }

    /* Get SR and test the IPL mask value */
    SR = getSR();

    int IPL_mask = (SR & SR_IPL) >> SRB_IPL;

    /* Any unmasked interrupts? Proceess them */
    if (level == 7 || level > IPL_mask)
    {
#ifdef STORMAGA
        /* Count accepted CPU interrupt entries, not merely requests. */
        frf_irq_entry_seq_v21++;
        frf_irq_last_level_v21=(uint32_t)level;
        frf_irq_last_sr_v21=SR;
        frf_irq_last_pc_v22=BE32(PC);
        frf_irq_last_mask_v22=(uint32_t)IPL_mask;
        if(level==2)frf_irq_level2_v22++;
        else if(level==3)frf_irq_level3_v22++;
        else if(level==6)frf_irq_level6_v22++;
#endif
        if (likely((SR & SR_S) == 0))
        {
            /* If we are not yet in supervisor mode, the USP needs to be updated */
            __asm__ volatile("mov "REG_USP_ASM", %w0": :"r"(A7));

            /* Load eiter ISP or MSP */
            if (unlikely((SR & SR_M) != 0))
            {
                __asm__ volatile("mov %w0, "REG_MSP_ASM:"=r"(A7));
            }
            else
            {
                __asm__ volatile("mov %w0, "REG_ISP_ASM:"=r"(A7));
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
        __asm__ volatile("strh %w1, [%0, #-8]!":"+r"(A7):"r"(SRcopy));
        __asm__ volatile("str %w1, [%0, #2]": :"r"(A7),"r"(PC));
        __asm__ volatile("strh %w1, [%0, #6]": :"r"(A7),"r"(vector));

        /* Set SR */
        setSR(SR);

        /* Get VBR */
        vbr = ctx->VBR;

        /* Load PC */
        __asm__ volatile("ldr %w0, [%1, %2]":"=r"(PC):"r"(vbr),"r"(vector)); 
    }
}

#ifdef STORMAGA
/* P132, as on the Pi 3 and Pi 4 (RC27). 0 never, 1 while the 68k has its instruction cache off, 2 always */
volatile uint8_t frf_cpu_interpreter;
volatile uint32_t frf_cpu_speed_ips;    /* wanted, instructions per second; 0: full speed */
static uint32_t frf_brake_ips,frf_brake_ticks,frf_brake_count; static uint64_t frf_brake_free;
/* Instructions are paid for in time: whoever is ahead waits, but an interrupt the 68k would take now does not wait with it. */
static __attribute__((noinline)) void frf_brake(struct M68KState *ctx)
{
    uint32_t want=frf_cpu_speed_ips,count; uint64_t f,now;
    __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(f));
    count=(uint32_t)vgetq_lane_u64(reserved_reg_q20,0);
    __asm__ volatile("isb; mrs %0, CNTPCT_EL0":"=r"(now)); now<<=8;                      /* ticks, 8 bits below the point */
    if(unlikely(want!=frf_brake_ips)){
        JumpCacheDrop();
        frf_brake_ips=want; frf_brake_ticks=want?(uint32_t)(((f<<8)+want/2)/want):0;
        frf_brake_count=count; frf_brake_free=now;
        if(!want)return;
    }
    const uint32_t ran=count-frf_brake_count; if(!ran)return;
    frf_brake_count=count;
    const uint64_t line=(f/15625u)<<8,most=(f/1000u)<<8;
    if((int64_t)(now-frf_brake_free)>(int64_t)line)frf_brake_free=now-line;              /* lost time: at most a scanline of it is made up for */
    frf_brake_free+=(uint64_t)ran*frf_brake_ticks;
    if((int64_t)(frf_brake_free-now)>(int64_t)most)frf_brake_free=now+most;
    while((int64_t)(frf_brake_free-now)>0){
        if(ctx->INT64 && (ctx->INTF.RESET || ctx->INTF.ARM_err || ctx->INTF.IPL>((getSR()&SR_IPL)>>SRB_IPL)))return;
        __asm__ volatile("isb; mrs %0, CNTPCT_EL0":"=r"(now)); now<<=8;
    }
}
/* with a speed limit every unit comes back here to be counted */
#define FRF_FREE_RUN likely(!(frf_brake_ips|frf_cpu_speed_ips))
#define FRF_BRAKE(ctx) do{ if(unlikely(frf_brake_ips|frf_cpu_speed_ips))frf_brake(ctx); }while(0)
#else
#define FRF_FREE_RUN 1
#define FRF_BRAKE(ctx) do{}while(0)
#endif
void InterpreterLoop()
{
    struct M68KState *ctx = getCTX();

    JumpCacheDrop();    /* a unit called from here must come back here */

    /* Prepare vector 0; 1 which gets added to the INSN_COUNTER after every executed instruction */
    asm volatile("mov v22.d[1], xzr\n\tmov v22.d[0], %0"::"r"(1));

    /* ARMCode pointer misused - it will hold interpreter jump table instead */
    extern INTERPRET_Function __interpreter_jumptable_start __attribute__((aligned(4096)));
    ARMCode = (uint64_t (*)())&__interpreter_jumptable_start;

    /* 
        Endless lope will break if and only if ARMCode pointer (register w12) 
        will be reset to NULL. This can happen in interpreter e.g. as a result 
        of writing to CACR.
    */
    do
    {
#ifndef PISTORM_ANY_MODEL
        if (unlikely(PC == 0)) {
            return;
        }
#endif
        /*
            Attempting to execute code at odd address throws exception.
        */
        if (unlikely((PC & 1) != 0)) {
            M68K_RaiseUnalignedPCException();
            continue;
        }

        /* 
            Small "improved" version of code below, saves register shuffling 
            done by gcc which does not handle the global register variables well
        */
        uint32_t opcode;
        void (*code)(uint32_t);
        asm volatile(
            "ldrh	%w0, [%2]\n\t"
            "ldr	%1, [%3, %w0, uxtw #3]\n\t"
            :"=r"(opcode), "=r"(code), "+r"(PC), "+r"(ARMCode)
        );
        code(opcode);

        /* Increase instruction counter */
        reserved_reg_q20 = vaddq_u64(reserved_reg_q20, reserved_reg_q22);
        FRF_BRAKE(ctx);

        /* Check if any interrupts are pending, modify PC and stack if necessary */
        if (unlikely(ctx->INT64 != 0))
        {
            ProcessIRQ(ctx);
        }
    } while(likely(ARMCode != NULL));
}

void TraceInterpreterLoop()
{
    struct M68KState *ctx = getCTX();

    /* Prepare vector 0; 1 which gets added to the INSN_COUNTER after every executed instruction */
    asm volatile("mov v22.d[1], xzr\n\tmov v22.d[0], %0"::"r"(1));

    /* ARMCode pointer misused - it will hold interpreter jump table instead */
    extern INTERPRET_Function __interpreter_jumptable_start __attribute__((aligned(4096)));
    ARMCode = (uint64_t (*)())&__interpreter_jumptable_start;

    /*
        Same as InterpreterLoop(), but additionally tracks whether the executed
        instruction was a "change of flow" instruction (globals.trace_branch_flag) and,
        depending on the T0/T1 trace bits, raises the trace exception after each
        instruction (T1) or only after a change-of-flow instruction (T0 alone,
        per the 68020/030/040 "trace on change of flow" mode).
    */
    do
    {
#ifndef PISTORM_ANY_MODEL
        if (unlikely(PC == 0)) {
            return;
        }
#endif
        globals.trace_branch_flag = false;

        /*
            Attempting to execute code at odd address throws exception.
        */
        if (unlikely((PC & 1) != 0)) {
            M68K_RaiseUnalignedPCException();
            continue;
        }

        uint32_t opcode;
        uint32_t insn_address = PC;
        void (*code)(uint32_t);
        asm volatile(
            "ldrh	%w0, [%2]\n\t"
            "ldr	%1, [%3, %w0, uxtw #3]\n\t"
            :"=r"(opcode), "=r"(code), "+r"(PC), "+r"(ARMCode)
        );
        code(opcode);

        /* Increase instruction counter */
        reserved_reg_q20 = vaddq_u64(reserved_reg_q20, reserved_reg_q22);

        /*
            Per the 68k exception priority rules, within Group 1 Trace has
            priority over Interrupt (and over Illegal Instruction / Privilege
            Violation). So check trace first. If a trace exception is taken,
            PC now points at the trace vector's handler - do NOT also process
            a pending interrupt on this same boundary (that would stack an
            interrupt frame with the wrong return address); it stays pending
            and is picked up on the next loop iteration instead.
        */
        bool traceTaken = false;
        {
            uint32_t tbits = getSR() & (SR_T0 | SR_T1);
            if (tbits == SR_T1) {
                M68K_RaiseTraceException(insn_address);
                traceTaken = true;
            } else if (tbits == SR_T0 && globals.trace_branch_flag) {
                M68K_RaiseTraceException(insn_address);
                traceTaken = true;
            }
        }

        /* Check if any interrupts are pending, modify PC and stack if necessary */
        if (!traceTaken && unlikely(ctx->INT64 != 0))
        {
            ProcessIRQ(ctx);
        }
    } while (likely(ARMCode != NULL) && (getSR() & (SR_T0 | SR_T1)) != 0);
}

void JITLoop()
{
    struct M68KState *ctx = getCTX();
    struct List *cache = ICache;
    struct LRU* lru = &LRU;
    HostChainSlot *slot = NULL;
    uint64_t slot_epoch = 0;

    while(1)
    {
#ifndef PISTORM_ANY_MODEL
        if (unlikely(PC == 0)) {
            return;
        }
#endif
        /*
            Find unit in the LRU, if faild in the hashtable and if that faild
            in the "dumpster" along old code portions from previous "cache flush EPOCH"
            based on the PC value
        */
        ARMCode = (void*)FindUnitQuick(lru, cache, ctx);

        /* Unit does not exists? It was neither found nor recycled. Translate! */
        if (unlikely(ARMCode == NULL))
        {
            struct M68KTranslationUnit *unit;
            uint32_t copyPC = ctx->PC;

            /* Get the code. This never fails */
            unit = M68K_GetTranslationUnit((void*)(uintptr_t)copyPC);

#if EMU68_USE_LRU
            LRU_InsertBlock(lru, unit);
#endif
            /* Load CPU context - it was saved in FindUnitQuick */
            M68K_LoadContext(ctx);

            /* Prepare ARM pointer in x12 */
            ARMCode = unit->mt_HostEntryPoint;
        }

#ifdef STORMAGA
        /* Sample PC at a real CPU-side boundary. No asynchronous reads of
         * spilled JIT PC are presented as architectural guest state. */
        {
            static uint32_t sampled=0;
            if((++sampled & 0xfffu)==0u) {
                frf_guest_pc_boundary_v21=BE32(PC);
                frf_cpu_block_sample_seq_v21++;
                if(__atomic_load_n(&p67_native_trace,__ATOMIC_RELAXED)){
                    frf_guest_sr_boundary_p66=swapVC(getSR());
                    frf_guest_int64_boundary_p66=__atomic_load_n(
                                          &ctx->INT64,__ATOMIC_RELAXED);
                    __asm__ volatile("mrs %0,cntpct_el0":"=r"(
                                          frf_cpu0_dispatch_ticks_p66));
                    const uint32_t pc=BE32(PC);
                    /* Safe direct RAM fetch. No read from custom/CIA/MMIO,
                     * firmware or unmapped space; same VA the JIT fetches. */
                    static uint32_t previous_pc;
                    const int recurring=pc==previous_pc||pc==0x3cd1e134u;
                    previous_pc=pc;
                    if(recurring&&(!p68_guest_probe_valid||p68_guest_probe_pc!=pc)&&
                       pc>=0x02000000u&&pc<0xeffffff0u&&!(pc&1u)){
                        /* Mapping helper is an ordinary C call; preserve
                         * live guest registers and x12 JIT entry explicitly. */
                        void *entry=(void*)ARMCode;
                        M68K_SaveContext(ctx);
                        const uintptr_t pa=mmu_virt2phys(pc);
                        const uintptr_t last=mmu_virt2phys(pc+15u);
                        if(pa>=0x02800000u&&pa<0x3d000000u&&last==pa+15u){
                            const volatile uint8_t *op=(const volatile uint8_t*)(uintptr_t)pc;
                            for(unsigned i=0;i<4u;i++)
                                p68_guest_opcode[i]=((uint32_t)op[i*4u]<<24u)|
                                    ((uint32_t)op[i*4u+1u]<<16u)|
                                    ((uint32_t)op[i*4u+2u]<<8u)|op[i*4u+3u];
                            p68_guest_regs[0]=ctx->D[0].u32;p68_guest_regs[1]=ctx->D[1].u32;
                            p68_guest_regs[2]=ctx->D[2].u32;p68_guest_regs[3]=ctx->D[3].u32;
                            p68_guest_regs[4]=ctx->A[0].u32;p68_guest_regs[5]=ctx->A[1].u32;
                            p68_guest_regs[6]=ctx->A[2].u32;p68_guest_regs[7]=ctx->A[7].u32;
                            p68_guest_probe_pa=(uint32_t)pa;
                            p68_guest_probe_pc=pc;
                            p68_guest_probe_valid=1u;
                        }else p68_guest_probe_valid=0u;
                        M68K_LoadContext(ctx);
                        ARMCode=entry;
                    }
                }
            }
        }
#endif
        /*
            Previous unit was left through a chained exit. If the epoch has not changed since then
            (the unit with the slot still exists) and the exit leads here, link it with this unit.
        */
        if (slot != NULL && FRF_FREE_RUN && slot_epoch == ctx->JIT_EPOCH && slot->cs_M68kAddress == PC)
        {
            slot->cs_HostEntry = (uintptr_t)ARMCode;
            slot->cs_Epoch = slot_epoch;
        }

        if (FRF_FREE_RUN)
            JumpCacheAdd(ctx, (uintptr_t)ARMCode);

        uintptr_t entry = (uintptr_t)ARMCode;

        /* Call the code */
        ARMCode();
        FRF_BRAKE(ctx);

        /* A chained exit which was not linked yet has left the address of its slot in x12 */
        slot = NULL;
        if ((uintptr_t)ARMCode != entry && ARMCode != NULL)
        {
            slot = GetChainSlot((uintptr_t)ARMCode);
            slot_epoch = ctx->JIT_EPOCH;
        }

        /* Check if any interrupts are pending, modify PC and stack if necessary */
        if (unlikely(ctx->INT64 != 0))
        {
            ProcessIRQ(ctx);
        }
        
        /* 
            If the JIT block cleared ARMCode (x12 register) e.g. as a result of
            writing to CACR, break the JIT loop and let the main loop decide which one
            to run again.
        */
        if (unlikely(ARMCode == 0)) return;
    }
}

void JITLoopWithCRC32()
{
    struct M68KState *ctx = getCTX();
    struct List *cache = ICache;

    /* Every unit is verified before it is executed in this loop, no chaining is allowed */
    ctx->JIT_EPOCH = JIT_EPOCH_NEXT_UNITS(ctx->JIT_EPOCH);
    LRU_InvalidateAll();

    while(1)
    {
#ifndef PISTORM_ANY_MODEL
        if (unlikely(PC == 0)) {
            return;
        }
#endif
        /*
            Find unit without checking LRU
        */
        struct M68KTranslationUnit *node = FindUnitNoLRU(cache);

        /* Save context, functions called below can */
        M68K_SaveContext(ctx);

        /* If unit was found, verify CRC32 */
        if (likely(node != NULL)) {
            node = M68K_VerifyUnitCRC32(node);
        }

        /* If unit was not found or was destroyed by VerifyUnit, translate it now */
        if (unlikely(node == NULL)) {
            node = M68K_GetTranslationUnit((uint16_t *)(uintptr_t)ctx->PC);
        }

        ARMCode = node->mt_HostEntryPoint;

        M68K_LoadContext(ctx);

#ifdef STORMAGA
        {
            static uint32_t sampled_crc=0;
            if((++sampled_crc & 0xfffu)==0u) {
                frf_guest_pc_boundary_v21=BE32(PC);
                frf_cpu_block_sample_seq_v21++;
                if(__atomic_load_n(&p67_native_trace,__ATOMIC_RELAXED)){
                    frf_guest_sr_boundary_p66=swapVC(getSR());
                    frf_guest_int64_boundary_p66=__atomic_load_n(
                                          &ctx->INT64,__ATOMIC_RELAXED);
                    __asm__ volatile("mrs %0,cntpct_el0":"=r"(
                                          frf_cpu0_dispatch_ticks_p66));
                    const uint32_t pc=BE32(PC);
                    /* Safe direct RAM fetch. No read from custom/CIA/MMIO,
                     * firmware or unmapped space; same VA the JIT fetches. */
                    static uint32_t previous_pc;
                    const int recurring=pc==previous_pc||pc==0x3cd1e134u;
                    previous_pc=pc;
                    if(recurring&&(!p68_guest_probe_valid||p68_guest_probe_pc!=pc)&&
                       pc>=0x02000000u&&pc<0xeffffff0u&&!(pc&1u)){
                        /* Mapping helper is an ordinary C call; preserve
                         * live guest registers and x12 JIT entry explicitly. */
                        void *entry=(void*)ARMCode;
                        M68K_SaveContext(ctx);
                        const uintptr_t pa=mmu_virt2phys(pc);
                        const uintptr_t last=mmu_virt2phys(pc+15u);
                        if(pa>=0x02800000u&&pa<0x3d000000u&&last==pa+15u){
                            const volatile uint8_t *op=(const volatile uint8_t*)(uintptr_t)pc;
                            for(unsigned i=0;i<4u;i++)
                                p68_guest_opcode[i]=((uint32_t)op[i*4u]<<24u)|
                                    ((uint32_t)op[i*4u+1u]<<16u)|
                                    ((uint32_t)op[i*4u+2u]<<8u)|op[i*4u+3u];
                            p68_guest_regs[0]=ctx->D[0].u32;p68_guest_regs[1]=ctx->D[1].u32;
                            p68_guest_regs[2]=ctx->D[2].u32;p68_guest_regs[3]=ctx->D[3].u32;
                            p68_guest_regs[4]=ctx->A[0].u32;p68_guest_regs[5]=ctx->A[1].u32;
                            p68_guest_regs[6]=ctx->A[2].u32;p68_guest_regs[7]=ctx->A[7].u32;
                            p68_guest_probe_pa=(uint32_t)pa;
                            p68_guest_probe_pc=pc;
                            p68_guest_probe_valid=1u;
                        }else p68_guest_probe_valid=0u;
                        M68K_LoadContext(ctx);
                        ARMCode=entry;
                    }
                }
            }
        }
#endif
        /* Call the code */
        ARMCode();
        FRF_BRAKE(ctx);

        /* Check if any interrupts are pending, modify PC and stack if necessary */
        if (unlikely(ctx->INT64 != 0))
        {
            ProcessIRQ(ctx);
        }

        /* 
            If the JIT block cleared ARMCode (x12 register) e.g. as a result of
            writing to CACR, break the JIT loop and let the main loop decide which one
            to run again.
        */
        if (unlikely(ARMCode == 0)) return;
    }
}

void MainLoop()
{
    struct M68KState *ctx = getCTX();

    LRU_InvalidateAll();

#ifdef STORMAGA
    extern int stormaga_pace_change_p126(void);
    extern void stormaga_pace_apply_p126(void);
    extern void stormaga_jit_defaults_p126(struct M68KState *);
    stormaga_jit_defaults_p126(ctx);
#endif
    M68K_LoadContext(ctx);

    /* The JIT loop is running forever */
    while(1)
    {
#ifdef STORMAGA
        /* P126: writes to JITCTRL, JITCTRL2 and CACR return here */
        if (unlikely(stormaga_pace_change_p126()))
        {
            M68K_SaveContext(ctx);
            stormaga_pace_apply_p126();
            LRU_InvalidateAll();
            setLastPC(0xffffffff);
            M68K_LoadContext(ctx);
        }
#endif
#if defined(BCM2712) && defined(PISTORM)
        if (unlikely(ctx->INTF.RESET)) {
            extern void bcm2712_handle_kbreset(struct M68KState *ctx);
#ifdef STORMAGA
            /* P132: the menu stops the 68k here for a pause, a reset or another CPU setting */
            extern int frf5_main_service(struct M68KState *);
            ctx->INTF.RESET=0; __asm__ volatile("dmb ish":::"memory");
            M68K_SaveContext(ctx);
            JumpCacheDrop();                    /* another CPU speed may have been asked for */
            if(frf5_main_service(ctx)){
                bcm2712_handle_kbreset(ctx);
                LRU_InvalidateAll();
                setLastPC(0xffffffff);
            }
            M68K_LoadContext(ctx);
#else
            M68K_SaveContext(ctx);
            bcm2712_handle_kbreset(ctx);
            LRU_InvalidateAll();
            setLastPC(0xffffffff);
            M68K_LoadContext(ctx);
#endif
        }
#endif
#ifndef PISTORM_ANY_MODEL
        if (unlikely(PC == 0)) {
            M68K_SaveContext(ctx);
            return;
        }
#endif
        /* Get SR register */
        uint32_t sr = vgetq_lane_u16(vreinterpretq_u16_u64(reserved_reg_q19), 5);

        /* If trace mode is enabled go to interpreter */
        if (unlikely((sr & (SR_T0 | SR_T1)) != 0))
        {
            JumpCacheDrop();
            TraceInterpreterLoop();
        }
#ifdef STORMAGA
        else if (unlikely(frf_cpu_interpreter > 1 || (frf_cpu_interpreter && !(getCACR() & CACR_IE))))
        {
            InterpreterLoop();
        }
#endif
        /* If caches are enabled, go into JIT loop */
        else if (likely(getCACR() & CACR_IE))
        {
            JITLoop();
        }
        /* Caches disabled and interpreter requested? */
        else if (ctx->JIT_CONTROL & JCCF_INTERPRETER)
        {
            InterpreterLoop();
        }
        /* Caches disabled but interpreter not requested, do it "the old way" */
        else
        {
            JumpCacheDrop();                    /* here every unit is checked before it runs: none may follow by itself */
            JITLoopWithCRC32();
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
