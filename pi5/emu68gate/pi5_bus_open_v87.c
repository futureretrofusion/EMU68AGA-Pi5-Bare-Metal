/* SPDX-License-Identifier: MIT
 * Pi5 genuine EMU68 BE JIT missing-bus access decoder.
 * Absence of RAM is not physical RAM. This only services data aborts
 * where the guest addresses 0xC80000..0xDFEFFF, excluding known MMIO.
 * C00000-C7FFFF is REAL 512KiB slow RAM and is never trapped here.
 * Unknown instructions, wrong base addresses or access sizes stay fatal.
 * v87: the original C-region open-bus translator only handled halfwords
 * and rejected ALL odd FARs. This rejected a legitimate byte read from
 * unmapped address $DC003F (v85 photo, ESR 0x96000007).
 * Extend ONLY exact A64 LDRB/LDURB/STRB/STURB no-writeback encodings.
 * Actual pinned EMU68 native JIT emits LDRSB Wt/LDURSB Wt for MOVE.B
 * (A0),Dn and (63,A0),Dn. These are zero-extended W registers containing
 * the sign-extended 8-bit value. On absent C-bus the byte floats 0xFF
 * and Wt becomes 0xFFFFFFFF. Other unsupported A64 opcodes stay fatal.
 * 32-bit C-region accesses remain deliberately unsupported until the
 * true faulting A64 instruction is reported.


 */
#include <stdint.h>
#include <stddef.h>
#define EXEC_VA UINT64_C(0x1020000000)
#define EXEC_LENGTH UINT64_C(0x200000)
#define OPEN_START UINT64_C(0x00c80000)
#define OPEN_END UINT64_C(0x00dff000)
#define GAYLE_START UINT64_C(0x00da8000)
#define GAYLE_END UINT64_C(0x00da9000)
/* v80: the 32MiB real Fast RAM mapping ends at $09FFFFFF.
 * Kickstart F9E844 probes the NEXT 1MiB boundary at $0A000004.
 * Unpopulated 68k bus reads float high; writes never stick.
 * Only the first 1MiB absence boundary is eligible for translation
 * fault handling, never arbitrary guest RAM addresses or MMIO. */
extern volatile uint32_t pi5_fast_ram_size_v81;
static int pi5_fast_boundary_v81(uint64_t far) {
    const uint32_t bytes=pi5_fast_ram_size_v81;
    if(bytes!=UINT32_C(320u<<20) &&
       bytes!=UINT32_C(256u<<20) &&
       bytes!=UINT32_C(192u<<20) &&
       bytes!=UINT32_C(128u<<20))return 0;
    const uint64_t first=UINT64_C(0x08000000)+bytes;
    return far>=first && far<first+UINT64_C(0x00100000);
}
typedef struct { uint64_t pc,far,insn,value,flags; } pi5_bus_record_t;
/* v80 independent proof of native 32-bit Fast RAM boundary handling. */
volatile uint64_t pi5_fast_probe_hits_v80;
volatile uint64_t pi5_fast_probe_reads_v80;
volatile uint64_t pi5_fast_probe_writes_v80;
volatile uint64_t pi5_fast_probe_last_far_v80;
volatile uint64_t pi5_fast_probe_last_insn_v80;
volatile uint64_t pi5_bus_accepted_v61;
volatile uint64_t pi5_bus_last_far_v61;
volatile uint64_t pi5_bus_last_word_v61;
volatile uint64_t pi5_bus_last_guest_pc_v61;
volatile uint64_t pi5_bus_repeat_v61;
volatile uint64_t pi5_bus_last_attempt_v61;
static volatile uint64_t pi5_bus_repeat_far_v61;
static volatile uint64_t pi5_bus_repeat_word_v61;
volatile pi5_bus_record_t pi5_bus_last16_v61[16];

/* For host tests, this pure decoder must not read arbitrary guest memory.
 * It receives the actual 32-bit A64 instruction and spilled x0..x30.
 * All supported encodings have NO base-register writeback.
 */
int pi5_bus_decode_v61(uint32_t ins,uint64_t esr,uint64_t far,
                        uint64_t regs[31],uint64_t *returned) {
    unsigned ec=(unsigned)((esr>>26)&63u);
    unsigned dfsc=(unsigned)(esr&63u);
    if(ec!=0x25u)return 0;
    const int fast_missing=pi5_fast_boundary_v81(far);
    if(fast_missing) {
        /* Exact observed Pi5 physical L2 translation miss DFSC=6.
         * Also allow L3 miss DFSC=7 if future MMU tables change. */
        if((dfsc!=6u && dfsc!=7u) || (far&3u))return 0;
    } else {
        if(dfsc!=7u || far<OPEN_START || far>=OPEN_END ||
           (far>=GAYLE_START && far<GAYLE_END))return 0;
    }
    if(!regs)return 0;
    unsigned rn=(ins>>5)&31u,rt=ins&31u;
    if(rn==31u)return 0; /* SP base requires separate validated handling */
    uint32_t unsigned_form=ins & UINT32_C(0xffc00000);
    uint32_t unscaled_form=ins & UINT32_C(0xffe00c00);
    unsigned mode=0; /* 1=unsigned imm12 scaled,2=signed imm9 unscaled */
    unsigned action=0; /* 1=halfword read,2=signed halfword,3=halfword write,
                         * 4=32-bit read,5=32-bit write (v80 only);
                         * 6=byte read,7=byte write,8=signed byte to Wt (v87). */
    if(unsigned_form==UINT32_C(0x79400000)) {mode=1;action=1;}
    else if(unsigned_form==UINT32_C(0x79c00000)){mode=1;action=2;}
    else if(unsigned_form==UINT32_C(0x79000000)){mode=1;action=3;}
    else if(unscaled_form==UINT32_C(0x78400000)){mode=2;action=1;}
    else if(unscaled_form==UINT32_C(0x78c00000)){mode=2;action=2;}
    else if(unscaled_form==UINT32_C(0x78000000)){mode=2;action=3;}
    else if(unsigned_form==UINT32_C(0xb9400000)){mode=3;action=4;}
    else if(unsigned_form==UINT32_C(0xb9000000)){mode=3;action=5;}
    else if(unscaled_form==UINT32_C(0xb8400000)){mode=4;action=4;}
    else if(unscaled_form==UINT32_C(0xb8000000)){mode=4;action=5;}
    else if(unsigned_form==UINT32_C(0x39400000)){mode=5;action=6;}
    else if(unsigned_form==UINT32_C(0x39000000)){mode=5;action=7;}
    else if(unscaled_form==UINT32_C(0x38400000)){mode=2;action=6;}
    else if(unscaled_form==UINT32_C(0x38000000)){mode=2;action=7;}
    else if(unsigned_form==UINT32_C(0x39c00000)){mode=5;action=8;}
    else if(unscaled_form==UINT32_C(0x38c00000)){mode=2;action=8;}
    if(!action || (fast_missing ? (action<4u || action>5u) :
                                 (action>=4u && action<=5u)))return 0;
    const unsigned bytes=(action>=6u)?1u:
                         (action>=4u)?4u:2u;
    /* Preserve original halfword alignment policy. Bytes may be odd,
     * but must be entirely inside absent memory; never overlap Gayle,
     * custom registers, ROM, or populated 512KiB Slow RAM. */
    if(!fast_missing) {
       if(bytes==2u && (far&1u))return 0;
       if(far+bytes>OPEN_END ||
          (far<GAYLE_END && far+bytes>GAYLE_START))return 0;
    }
    unsigned write=(esr & UINT64_C(0x40))!=0u;
    if(write!=(action==3u || action==5u || action==7u))return 0;
    int64_t offset;
    if(mode==1) offset=(int64_t)(((ins>>10)&0xfffu)*2u);
    else if(mode==3)offset=(int64_t)(((ins>>10)&0xfffu)*4u);
    else if(mode==5)offset=(int64_t)((ins>>10)&0xfffu);
    else {
       int32_t imm9=(int32_t)((ins>>12)&511u);
       if(imm9&256)imm9-=512;
       offset=imm9;
    }
    if((uint64_t)((int64_t)regs[rn]+offset)!=far)return 0;
    if(action==6u) {
        if(rt!=31u)regs[rt]=UINT64_C(0x000000ff);
        if(returned)*returned=UINT64_C(0x000000ff);
    } else if(action==8u) {
        /* LDRSB/LDURSB into Wt: sign-extend byte to 32-bit Wt, then
         * AArch64 zero-extends that W value into physical Xt. */
        if(rt!=31u)regs[rt]=UINT64_C(0x00000000ffffffff);
        if(returned)*returned=UINT64_C(0x00000000ffffffff);
    } else if(action==1u) {
        if(rt!=31u)regs[rt]=UINT64_C(0x0000ffff);
       if(returned)*returned=UINT64_C(0x0000ffff);
    } else if(action==2u) {
       /* Generated LDRSH/LDURSH writes Wt: sign-extension to 32-bit
        * and zero-extension of that 32-bit value to X register.
        */
       if(rt!=31u)regs[rt]=UINT64_C(0x00000000ffffffff);
       if(returned)*returned=UINT64_C(0x00000000ffffffff);
    } else if(action==4u) {
       /* Unpopulated 68k memory is an open bus. No writable backing
        * exists: subsequent NOT.L/STORE cannot stick, allowing the
        * original Kickstart RAM sizing routine to terminate normally.
        * AArch64 Wt writes zero-extend into Xt. */
       if(rt!=31u)regs[rt]=UINT64_C(0x00000000ffffffff);
       if(returned)*returned=UINT64_C(0x00000000ffffffff);
    } else {
       /* No actual memory is changed for an absent-bus write. */
       if(returned)*returned=0u;
    }
    return 1;
}
#ifndef PI5_BUS_HOST_TEST
static void clean_poc(const volatile void *addr) {
    __asm__ volatile("dc cvac,%0"::"r"(addr):"memory");
}
static void log_cleanup(void) {
    clean_poc(&pi5_bus_accepted_v61);
    clean_poc(&pi5_bus_last_far_v61);
    clean_poc(&pi5_bus_last_word_v61);
    clean_poc(&pi5_bus_last_guest_pc_v61);
    clean_poc(&pi5_bus_repeat_v61);
    clean_poc(&pi5_bus_last_attempt_v61);
    __asm__ volatile("dsb ish":::"memory");
}
/* Called from the BE EL1 data abort vector, after saving all x0..x30.
 * ES R/FAR/ELR are read before the MMU is altered. This is not called
 * during normal JIT execution.
 */
int pi5_bus_emulate_v61(uint64_t esr,uint64_t far,uint64_t elr,
                         uint64_t regs[31]) {
    if(elr<EXEC_VA || elr>=EXEC_VA+EXEC_LENGTH-4u ||
       !regs || ((esr>>26)&63u)!=0x25u)return 0;
    uint32_t stored=*(volatile const uint32_t *)(uintptr_t)elr;
    uint32_t ins=__builtin_bswap32(stored);
    pi5_bus_last_attempt_v61=ins;
    clean_poc(&pi5_bus_last_attempt_v61);
    __asm__ volatile("dsb ish":::"memory");
    /* The decoder only touches Wt after all guards are satisfied.
     * Reject an infinite faulting poll, rather than silently spinning.
     */
    uint64_t rep=(pi5_bus_repeat_far_v61==far &&
                  pi5_bus_repeat_word_v61==ins)?
                 pi5_bus_repeat_v61+1u:1u;
    if(rep>32u)return 0;
    uint64_t value=0;
    if(!pi5_bus_decode_v61(ins,esr,far,regs,&value))return 0;
    pi5_bus_repeat_far_v61=far;
    pi5_bus_repeat_word_v61=ins;
    pi5_bus_repeat_v61=rep;
    uint64_t n=pi5_bus_accepted_v61;
    /* Last 16 accepted bus transactions; low flags = 2/4-byte size,
     * bit8 = write. Real MMU unpopulated pages remain unmapped.
     */
    {
        volatile pi5_bus_record_t *record=&pi5_bus_last16_v61[n&15u];
        record->pc=regs[18];record->far=far;
        record->insn=ins;record->value=value;
        const unsigned sz=(ins & UINT32_C(0x3f000000))==UINT32_C(0x39000000) ||
                 (ins & UINT32_C(0x3f000000))==UINT32_C(0x38000000)?
                 1u:(pi5_fast_boundary_v81(far)?4u:2u);
        record->flags=sz|
                      ((esr&64u)?256u:0u);
        clean_poc(record);
        clean_poc((const volatile uint8_t*)record+sizeof(*record)-1u);
    }
    if(pi5_fast_boundary_v81(far)) {
        pi5_fast_probe_hits_v80++;
        if(esr&64u)pi5_fast_probe_writes_v80++;
        else pi5_fast_probe_reads_v80++;
        pi5_fast_probe_last_far_v80=far;
        pi5_fast_probe_last_insn_v80=ins;
        clean_poc(&pi5_fast_probe_hits_v80);
        clean_poc(&pi5_fast_probe_reads_v80);
        clean_poc(&pi5_fast_probe_writes_v80);
        clean_poc(&pi5_fast_probe_last_far_v80);
        clean_poc(&pi5_fast_probe_last_insn_v80);
    }
    pi5_bus_accepted_v61=n+1u;
    pi5_bus_last_far_v61=far;
    pi5_bus_last_word_v61=ins;
    pi5_bus_last_guest_pc_v61=regs[18];
    log_cleanup();
    return 1;
}
#endif
