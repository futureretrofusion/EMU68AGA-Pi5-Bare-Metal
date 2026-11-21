/* SPDX-License-Identifier: MIT */
#include "rommap.h"

#define F8_BASE UINT32_C(0x00f80000)
#define E0_BASE UINT32_C(0x00e00000)
#define BANK_BYTES UINT32_C(0x00080000)
#define A24_MASK UINT32_C(0x00ffffff)
#define KICK_ID UINT16_C(0x1114)
#define JMP_ABS UINT16_C(0x4ef9)

static int header_valid(const uint8_t *d) {
    if(!d) return 0;
    const uint16_t id=(uint16_t)((unsigned)d[0]<<8 | (unsigned)d[1]);
    const uint16_t jump=(uint16_t)((unsigned)d[2]<<8 | (unsigned)d[3]);
    return (id==KICK_ID || id==UINT16_C(0x1111) ||
            id==UINT16_C(0x1116)) && jump==JMP_ABS;
}
int pi5_rommap_init(pi5_rommap_t *out, const uint8_t *data,size_t bytes) {
    if(!out) return -1;
    *out=(pi5_rommap_t){0};
    if(!data || (bytes!=PI5_ROM_512K && bytes!=PI5_ROM_1M))
        return -1;
    const uint32_t main_offset=bytes==PI5_ROM_1M ? BANK_BYTES : 0u;
    if(!header_valid(data+main_offset)) return -2;
    if(bytes==PI5_ROM_1M && !header_valid(data)) return -3;
    *out=(pi5_rommap_t){data,bytes,main_offset,1u};
    return 0;
}
void pi5_rommap_set_overlay(pi5_rommap_t *rom,int overlay) {
    if(rom && rom->raw) rom->overlay=(uint8_t)(overlay!=0);
}
int pi5_rommap_read8(const pi5_rommap_t *rom,uint32_t guest_addr,
                     uint8_t *out) {
    if(out) *out=0;
    if(!rom || !out || !rom->raw ||
       (rom->raw_bytes!=PI5_ROM_512K && rom->raw_bytes!=PI5_ROM_1M))
        return -1;
    if(guest_addr>A24_MASK) return -2; /* Strict A24 decoder for stage 1 */
    uint32_t offset;
    if(guest_addr>=F8_BASE) {
        offset=rom->f8_offset+guest_addr-F8_BASE;
    } else if(rom->raw_bytes==PI5_ROM_1M &&
              guest_addr>=E0_BASE && guest_addr<E0_BASE+BANK_BYTES) {
        offset=guest_addr-E0_BASE;
    } else if(rom->overlay && guest_addr<BANK_BYTES) {
        offset=rom->f8_offset+guest_addr;
    } else {
        return -2;
    }
    if(offset>=rom->raw_bytes) return -2;
    *out=rom->raw[offset];
    return 0;
}
int pi5_rommap_read16(const pi5_rommap_t *rom,uint32_t addr,
                      uint16_t *out) {
    if(!out || (addr&1u)) return -1;
    uint8_t a=0,b=0;
    if(pi5_rommap_read8(rom,addr,&a)!=0 ||
       pi5_rommap_read8(rom,addr+1u,&b)!=0)
        return -2;
    *out=(uint16_t)(((uint16_t)a<<8)|(uint16_t)b);
    return 0;
}
int pi5_rommap_read32(const pi5_rommap_t *rom,uint32_t addr,
                      uint32_t *out) {
    if(!out || (addr&1u)) return -1;
    uint16_t a=0,b=0;
    if(pi5_rommap_read16(rom,addr,&a)!=0 ||
       pi5_rommap_read16(rom,addr+2u,&b)!=0)
        return -2;
    *out=((uint32_t)a<<16)|(uint32_t)b;
    return 0;
}
int pi5_rommap_reset_header(const pi5_rommap_t *rom,
                            uint32_t *id_and_jump,uint32_t *entry_pc) {
    if(!id_and_jump || !entry_pc) return -1;
    uint32_t id=0,pc=0;
    if(pi5_rommap_read32(rom,0,&id)!=0 ||
       pi5_rommap_read32(rom,4,&pc)!=0)
        return -2;
    if((id&0xffffu)!=JMP_ABS || (pc&1u) ||
       pc<F8_BASE || pc>A24_MASK)
        return -3;
    *id_and_jump=id;
    *entry_pc=pc;
    return 0;
}
