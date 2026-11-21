/* SPDX-License-Identifier: MIT
 * Original Emu68 AArch64 BE native JIT v89: synchronous AGA register writes.
 * Decode only exact STRB/H/W and STURB/H/W, no pre/post indexing.
 * Word/byte order follows the original BE guest. Permission fault
 * DFSC=0xf (L3), WnR=1, EC=0x25.
 */
#include <stdint.h>
#include <stddef.h>
#include "pi5_aga_sync_mmio_v89.h"
#define V89_CUSTOM_START UINT64_C(0x00dff000)
#define V89_CUSTOM_END UINT64_C(0x00dff200)
#define EXEC_VA UINT64_C(0x1020000000)
#define EXEC_LENGTH UINT64_C(0x00200000)
int pi5_custom_decode_v89(uint32_t ins,uint64_t esr,uint64_t far,
                          const uint64_t regs[31],
                          pi5_custom_write_v89_t *cmd){
    if(!regs || !cmd || ((esr>>26)&63u)!=0x25u ||
       (esr&63u)!=15u || !(esr&UINT64_C(0x40)))return 0;
    if(far<V89_CUSTOM_START || far>=V89_CUSTOM_END)return 0;
    const unsigned rn=(ins>>5)&31u,rt=ins&31u;
    if(rn==31u)return 0;
    const uint32_t scaled=ins&UINT32_C(0xffc00000);
    const uint32_t unscaled=ins&UINT32_C(0xffe00c00);
    unsigned size=0u,mode=0u;
    if(scaled==UINT32_C(0x39000000)) {size=1u;mode=1u;}
    else if(scaled==UINT32_C(0x79000000)){size=2u;mode=1u;}
    else if(scaled==UINT32_C(0xb9000000)){size=4u;mode=1u;}
    else if(unscaled==UINT32_C(0x38000000)){size=1u;mode=2u;}
    else if(unscaled==UINT32_C(0x78000000)){size=2u;mode=2u;}
    else if(unscaled==UINT32_C(0xb8000000)){size=4u;mode=2u;}
    if(!size || far+size>V89_CUSTOM_END || (far&(size-1u)))
        return 0;
    int64_t offset=0;
    if(mode==1u)offset=(int64_t)(((ins>>10)&0xfffu)*size);
    else {
        int32_t imm9=(int32_t)((ins>>12)&511u);
        if(imm9&256)imm9-=512;
        offset=imm9;
    }
    if((uint64_t)((int64_t)regs[rn]+offset)!=far)return 0;
    cmd->addr=(uint32_t)far;
    cmd->size=size;
    const uint32_t v=rt==31u?0u:(uint32_t)regs[rt];
    cmd->value=size==1u?v&255u:size==2u?v&65535u:v;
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
    if(far<V89_CUSTOM_START || far>=V89_CUSTOM_END)
        return 0;
    const uint32_t stored=*(volatile uint32_t *)(uintptr_t)elr;
    const uint32_t opcode=__builtin_bswap32(stored);
    pi5_custom_write_v89_t w={0};
    if(!pi5_custom_decode_v89(opcode,esr,far,regs,&w))
        return 0;
    if(!pi5_live_custom_write_v89(w.addr,w.size,w.value))
        return 0;
    pi5_v89_custom_writes++;
    if(w.addr==UINT32_C(0x00dff024) && w.size==2u)
        pi5_v89_dsklen_writes++;
    pi5_v89_last_custom_addr=w.addr;
    pi5_v89_last_custom_value=w.value;
    return 1;
}
#endif
