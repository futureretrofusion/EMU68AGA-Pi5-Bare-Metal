/* SPDX-License-Identifier: MIT
 * BCM2712 C0/D0 HVS read-only external scanout pointer filter.
 * Reg offsets match Linux vc4_regs.h SCALER6[_D]_DISPX_CTRL0/STATUS/DL.
 */
#ifndef FRF_PI5_HVS_WITNESS_P35_H
#define FRF_PI5_HVS_WITNESS_P35_H
#include <stdint.h>
typedef struct {
    uint32_t boot_list;
    uint32_t candidate;
    uint8_t stable;
    uint8_t reserved[3];
} frf_p35_hvs_chan_t;
static inline unsigned frf_p35_hvs_chan_reg(
      unsigned dstep,unsigned chan,unsigned type) {
    const unsigned base=dstep?0x100u+chan*0x40u:0x30u+chan*0x20u;
    return base+(type==1u?(dstep?0x18u:0x14u):
                 type==2u?(dstep?0x1cu:0x18u):0u);
}
static inline unsigned frf_p35_hvs_witness_step(
      frf_p35_hvs_chan_t *c,
      uint32_t ctrl,uint32_t stat,uint32_t list_reg) {
    if(!c)return 0u;
    const uint32_t list=list_reg&0xfffu;
    const unsigned mode=(stat>>13u)&3u;
    const int eligible=(ctrl&UINT32_C(0x80000000))!=0u &&
                        (mode==2u || mode==3u) &&
                        list!=0u && list!=c->boot_list;
    if(!eligible) {
        c->stable=0u;
        c->candidate=0u;
    } else if(c->candidate==list) {
        if(c->stable<3u)++c->stable;
    } else {
        c->candidate=list;
        c->stable=1u;
    }
    return c->stable>=3u;
}
#endif
