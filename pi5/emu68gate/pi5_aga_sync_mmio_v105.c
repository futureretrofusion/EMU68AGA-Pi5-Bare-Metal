/* SPDX-License-Identifier: MIT
 * Original Emu68 AArch64 BE native JIT v89: synchronous AGA register writes.
 * Decode only exact STRB/H/W and STURB/H/W, no pre/post indexing.
 * Word/byte order follows the original BE guest. Permission fault
 * DFSC=0xf (L3), WnR=1, EC=0x25.
 */
#include <stdint.h>
#include <stddef.h>
#include "pi5_aga_sync_mmio_v91.h"
static int is_cia_shadow_v98(uint64_t a) {
    return (a>=UINT64_C(0x00bfe000) && a<UINT64_C(0x00bff000)) ||
           (a>=UINT64_C(0x00bfd000) && a<UINT64_C(0x00bfe000)) ||
           (a>=UINT64_C(0x00bfa000) && a<UINT64_C(0x00bfb000));
}
extern int pi5_live_cia_write_v98(uint32_t,unsigned,uint32_t);
#define V89_CUSTOM_START UINT64_C(0x00dff000)
#define V89_CUSTOM_END UINT64_C(0x00dff200)
#define EXEC_VA UINT64_C(0x1020000000)
#define EXEC_LENGTH UINT64_C(0x00200000)
int pi5_custom_decode_v89(uint32_t ins,uint64_t esr,uint64_t far,
                          const uint64_t regs[31],
                          pi5_custom_write_v89_t *cmd){
    if(!regs || !cmd || ((esr>>26)&63u)!=0x25u ||
       (esr&63u)!=15u || !(esr&UINT64_C(0x40)))return 0;
    const int iscustom=(far>=V89_CUSTOM_START && far<V89_CUSTOM_END);
    const int iscia=is_cia_shadow_v98(far);
    if(!iscustom && !iscia)return 0;
    const unsigned rn=(ins>>5)&31u,rt=ins&31u;
    const unsigned size=1u<<((ins>>30)&3u);
    if(rn==31u || size>4u)return 0; /* SP and 64-bit/custom unsupported */
    uint64_t address=0,new_base=0;
    unsigned writeback=0;
    /* Non-vector STR[B/H/W] unsigned imm12. */
    if((ins&UINT32_C(0x3fc00000))==UINT32_C(0x39000000)){
        address=regs[rn]+(uint64_t)((ins>>10)&4095u)*size;
    } else if((ins&UINT32_C(0x3fe00000))==UINT32_C(0x38000000)){
        const unsigned mode=(ins>>10)&3u;
        int64_t imm=(int64_t)((ins>>12)&511u);
        if(imm&256)imm-=512;
        if(mode==2u)return 0; /* unprivileged STTR, not regular STR */
        if(mode==0u) address=regs[rn]+(uint64_t)imm;
        else if(mode==1u){ /* post-index uses ORIGINAL base as address */
            if(rn==rt)return 0; /* architectural constrained unpredictable */
            address=regs[rn];new_base=regs[rn]+(uint64_t)imm;writeback=1;
        } else { /* pre-index */
            if(rn==rt)return 0;
            new_base=regs[rn]+(uint64_t)imm;address=new_base;writeback=1;
        }
    } else if((ins&UINT32_C(0x3fe00c00))==UINT32_C(0x38200800)){
        /* Register offset STR with legal extend options. */
        const unsigned rm=(ins>>16)&31u,option=(ins>>13)&7u;
        const unsigned scaled=(ins>>12)&1u;
        if(rm==31u)return 0; /* reject ambiguous zero register offsets */
        uint64_t offset=0;
        switch(option){
          case 2u: offset=(uint32_t)regs[rm];break; /* UXTW */
          case 3u: offset=regs[rm];break;           /* UXTX / LSL */
          case 6u: offset=(uint64_t)(int64_t)(int32_t)regs[rm];break; /* SXTW */
          case 7u: offset=regs[rm];break;           /* SXTX */
          default:return 0;
        }
        if(scaled)offset<<=((size==1u)?0u:(size==2u)?1u:2u);
        address=regs[rn]+offset;
    } else return 0;
    const uint64_t end=iscustom?V89_CUSTOM_END:
        ((far & ~UINT64_C(0xfff))+UINT64_C(0x1000));
    /* Native ARM permits an unaligned 32-bit STR at a *word-aligned*
     * Amiga custom-register location (e.g. $DFF072). 680x0 MOVE.L
     * must be delivered to the 16-bit bus as two consecutive words,
     * rather than being rejected for failing A64 4-byte alignment. */
    if(address!=far || far+size>end ||
       (iscustom ? (size>1u && (far&1u)) : (size!=1u)))return 0;
    cmd->addr=(uint32_t)far;
    cmd->size=size;
    const uint32_t v=rt==31u?0u:(uint32_t)regs[rt];
    cmd->value=size==1u?v&255u:size==2u?v&65535u:v;
    cmd->writeback=writeback;
    cmd->base_reg=rn;
    cmd->new_base=new_base;
    return 1;
}
#ifndef PI5_CUSTOM_HOST_TEST
/* Observed register writes are not "fixed" by modifying the JIT or
 * guest 68K registers. The guest executes one original native STORE
 * via an exact single-instruction emulation in EL1 and resumes at
 * ELR+4 with every original register unchanged. */
volatile uint32_t pi5_v89_custom_writes,pi5_v89_dsklen_writes;
volatile uint32_t pi5_v89_last_custom_addr,pi5_v89_last_custom_value;
int pi5_custom_emulate_v89(uint64_t esr,uint64_t far,uint64_t elr,
                           uint64_t regs[31]){
    if(elr<EXEC_VA || elr>=EXEC_VA+EXEC_LENGTH-4u ||
       !regs || ((esr>>26)&63u)!=0x25u)
        return 0;
    if(!((far>=V89_CUSTOM_START && far<V89_CUSTOM_END) ||
         is_cia_shadow_v98(far)))return 0;
    const uint32_t stored=*(volatile uint32_t *)(uintptr_t)elr;
    const uint32_t opcode=__builtin_bswap32(stored);
    pi5_custom_write_v89_t w={0};
    if(!pi5_custom_decode_v89(opcode,esr,far,regs,&w))
        return 0;
    const int iscia=is_cia_shadow_v98(w.addr);
    if(!(iscia?pi5_live_cia_write_v98(w.addr,w.size,w.value):
         pi5_live_custom_write_v89(w.addr,w.size,w.value)))
        return 0;
    if(w.writeback)regs[w.base_reg]=w.new_base; /* saved exception frame */
    pi5_v89_custom_writes++;
    if(w.addr==UINT32_C(0x00dff024) && w.size==2u)
        pi5_v89_dsklen_writes++;
    pi5_v89_last_custom_addr=w.addr;
    pi5_v89_last_custom_value=w.value;
    return 1;
}
#endif
