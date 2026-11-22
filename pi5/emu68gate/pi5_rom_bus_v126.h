/* SPDX-License-Identifier: MIT
 * Pi5 v1.26 native-JIT ROM bus stores.
 * A real Amiga Kickstart ROM is read-only. 680x0 RAM-probe writes to its
 * address range must have no physical effect, not abort the ARM CPU.
 * Accept only architecturally decoded native A64 STR[B/H/W] with a
 * validated FAR, on one of the original guest ROM apertures.
 * Reject SIMD, 64-bit, unprivileged, unknown or unsafe forms.
 */
#ifndef PI5_ROM_BUS_V126_H
#define PI5_ROM_BUS_V126_H
#include <stdint.h>
#define PI5_V126_ROM_F8 UINT64_C(0x00f80000)
#define PI5_V126_ROM_F8_END UINT64_C(0x01000000)
#define PI5_V126_ROM_E0 UINT64_C(0x00e00000)
#define PI5_V126_ROM_E0_END UINT64_C(0x00e80000)
#define PI5_V126_RX UINT64_C(0x1020000000)
#define PI5_V126_JIT_LENGTH UINT64_C(0x00200000)

typedef struct {
    uint32_t far, value, size, rn, rt;
    uint32_t writeback;
    uint64_t new_base;
} pi5_rom_bus_store_v126_t;

static inline int pi5_rom_bus_decode_v126(uint32_t op,uint64_t esr,
   uint64_t far,uint64_t elr,const uint64_t regs[31],
   pi5_rom_bus_store_v126_t *out)
{
    if(!regs || !out || ((esr>>26)&63u)!=0x25u ||
       !(esr&UINT64_C(0x40)) || ((esr&63u)!=15u) ||
       (esr&UINT64_C(0x480)) || /* FnV or stage-1 page-table walk */
       elr<PI5_V126_RX ||
       elr>=PI5_V126_RX+PI5_V126_JIT_LENGTH-4u ||
       (elr&3u)) return 0;
    uint64_t rom_end=0;
    if(far>=PI5_V126_ROM_F8 && far<PI5_V126_ROM_F8_END)
        rom_end=PI5_V126_ROM_F8_END;
    else if(far>=PI5_V126_ROM_E0 && far<PI5_V126_ROM_E0_END)
        rom_end=PI5_V126_ROM_E0_END;
    else return 0;
    const uint32_t rn=(op>>5)&31u,rt=op&31u;
    const uint32_t size=1u<<((op>>30)&3u);
    if(rn==31u || size>4u)return 0; /* SP/64bit source not required */
    uint64_t address=0,new_base=0;uint32_t wb=0;
    if((op&UINT32_C(0x3fc00000))==UINT32_C(0x39000000)) {
        address=regs[rn]+((uint64_t)((op>>10)&4095u)*size);
    } else if((op&UINT32_C(0x3fe00000))==UINT32_C(0x38000000)) {
        const uint32_t mode=(op>>10)&3u;
        int64_t off=(int64_t)((op>>12)&511u);
        if(off&256)off-=512;
        if(mode==2u)return 0; /* unprivileged STTR */
        if(mode==0u)address=regs[rn]+(uint64_t)off;
        else {
            if(rn==rt)return 0; /* writeback alias constrained */
            new_base=regs[rn]+(uint64_t)off;
            address=mode==1u?regs[rn]:new_base;
            wb=1u;
        }
    } else if((op&UINT32_C(0x3fe00c00))==UINT32_C(0x38200800)) {
        uint32_t rm=(op>>16)&31u,ex=(op>>13)&7u,scaled=(op>>12)&1u;
        if(rm==31u)return 0;
        uint64_t off=0;
        switch(ex) {
            case 2u:off=(uint32_t)regs[rm];break; /* UXTW */
            case 3u:off=regs[rm];break;           /* LSL/UXTX */
            case 6u:off=(uint64_t)(int64_t)(int32_t)regs[rm];break;
            case 7u:off=regs[rm];break;
            default:return 0;
        }
        if(scaled)off<<=(size==1u?0u:(size==2u?1u:2u));
        address=regs[rn]+off;
    } else return 0;
    /* Preserve 68K address-error behavior and avoid stores that span
     * different AArch64/Amiga memory pages. This also guards overflows. */
    if(address!=far || far+size<far || far+size>rom_end ||
       (size>1u && (far&1u)) ||
       ((far&UINT64_C(0xfff))+size>0x1000u)) return 0;
    const uint32_t v=rt==31u?0u:(uint32_t)regs[rt];
    out->far=(uint32_t)far;out->rn=rn;out->rt=rt;
    out->size=size;out->writeback=wb;out->new_base=new_base;
    out->value=size==1u?v&255u:size==2u?v&65535u:v;
    return 1;
}
#endif
