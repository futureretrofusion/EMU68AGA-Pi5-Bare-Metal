/* Original VideoCore.card blank_screen() request. */
#ifndef FRF_P49_SCREEN_SWITCH_H
#define FRF_P49_SCREEN_SWITCH_H
#include "frf_pi5_p44_p96_mailbox.h"
static inline int frf_p49_screen_switch(volatile uint8_t *p,uint32_t n,unsigned *owner){
 if(!p||!owner||n!=28u||frf_p44_rd32(p)!=28u||
    frf_p44_rd32(p+4u)!=0u||frf_p44_rd32(p+8u)!=0x40003u||
    frf_p44_rd32(p+12u)!=4u||frf_p44_rd32(p+16u)!=0u||
    frf_p44_rd32(p+24u)!=0u)return 0;
 uint32_t raw=frf_p44_rd32(p+20u);
 /* Original 68k driver stores the flag without LE32(). Accept both. */
 if(raw!=0u&&raw!=1u&&raw!=0x01000000u)return 0;
 *owner=raw?1u:2u; /* 1 native, 2 RTG */
 frf_p44_wr32(p+20u,raw?1u:0u);
 frf_p44_wr32(p+16u,0x80000004u);
 frf_p44_wr32(p+4u,0x80000000u);
 return 1;
}
#endif
