/* SPDX-License-Identifier: MIT
 * Pi5 onboard fan: GPIO45, active low, RP1 bank 2 pin 11.
 * Same control polarity as local Circle cputhrottle.cpp.
 * Only call after successful live RP1 DWC3 identity validation.
 * Do not change clocks, PWM clocks, voltage or thermal protection. */
#ifndef PI5_FAN_V168_H
#define PI5_FAN_V168_H
#include <stdint.h>
#define FAN_CTRL_V168 UINT64_C(0x1f000d805c)
#define FAN_PAD_V168 UINT64_C(0x1f000f8030)
#define FAN_RIO_V168 UINT64_C(0x1f000e8000)
#define FAN_BIT_V168 (1u<<11)
typedef uint32_t (*fan_rd_v168)(uint64_t);
typedef void (*fan_wr_v168)(uint64_t,uint32_t);
static inline unsigned pi5_fan_on_v168(fan_rd_v168 rd,fan_wr_v168 wr){
 const uint32_t ctrl=rd(FAN_CTRL_V168),pad=rd(FAN_PAD_V168);
 const uint32_t out=rd(FAN_RIO_V168),oe=rd(FAN_RIO_V168+4);
 if(ctrl==0xffffffffu||pad==0xffffffffu||out==0xffffffffu||oe==0xffffffffu||
    ctrl==0xdeaddeadu||pad==0xdeaddeadu||out==0xdeaddeadu||oe==0xdeaddeadu)return 2;
 /* Preload low before selecting RIO. Atomic aliases affect only GPIO45. */
 wr(FAN_RIO_V168+0x3000,FAN_BIT_V168);
 wr(FAN_RIO_V168+0x2004,FAN_BIT_V168);
 /* Normal pad output, no pulls, input enabled for readback. */
 const uint32_t p=(pad&~0x8cu)|0x40u;
 const uint32_t c=(ctrl&~0x3f01fu)|5u;
 wr(FAN_PAD_V168,p);
 wr(FAN_CTRL_V168,c);
 if((rd(FAN_CTRL_V168)&0x3f01fu)!=5u ||
    (rd(FAN_PAD_V168)&0xccu)!=0x40u ||
    (rd(FAN_RIO_V168)&FAN_BIT_V168) ||
    !(rd(FAN_RIO_V168+4)&FAN_BIT_V168))return 3;
 return 1;
}
#endif
