/* SPDX-License-Identifier: MIT
 * RP1 PWM1 channel 3, GPIO45 function 0, active-low.
 * 50MHz crystal / 2078 = 24.06kHz. Other channels untouched.
 */
#ifndef PI5_FAN_V171_H
#define PI5_FAN_V171_H
#include "pi5_fan_v168.h"
#define F170_CLK UINT64_C(0x1f00018084)
#define F170_PWM UINT64_C(0x1f0009c000)
#define F170_RANGE 2078u
static inline unsigned fan_target_v170(unsigned temp,unsigned prev){
 if(temp>=75000 || (prev==100 && temp>=72000))return 100;
 if(temp>=67500 || (prev>=70 && temp>=64500))return 70;
 if(temp>=60000 || (prev>=50 && temp>=57000))return 50;
 return 30;
}
static inline int fan_good_v170(uint32_t x){return x!=0xffffffffu&&x!=0xdeaddeadu;}
static inline int fan_pwm_v171(fan_rd_v168 rd,fan_wr_v168 wr,unsigned pct){
 if(pct<30||pct>=100)return -1;
 uint32_t g=rd(F170_PWM),c=rd(F170_CLK),di=rd(F170_CLK+4),df=rd(F170_CLK+8),p=rd(FAN_CTRL_V168);
 if(!fan_good_v170(g)||!fan_good_v170(c)||!fan_good_v170(di)||!fan_good_v170(df)||!fan_good_v170(p))return -2;
 if((c&0xbe0u)!=0x840u||di!=1||df!=0){
    if(g&7u)return -3;
    wr(F170_CLK,c&~0x800u);
    wr(F170_CLK+4,1);wr(F170_CLK+8,0);
    wr(F170_CLK,(c&~0xbe0u)|0x840u);
    if((rd(F170_CLK)&0xbe0u)!=0x840u||rd(F170_CLK+4)!=1||rd(F170_CLK+8)!=0)return -4;
 }
 const uint32_t duty=(F170_RANGE*pct+50)/100;
 wr(F170_PWM+0x44,0x109u);
 wr(F170_PWM+0x48,F170_RANGE);
 wr(F170_PWM+0x4c,0);
 wr(F170_PWM+0x50,duty);
 wr(F170_PWM,(g&~0x80000000u)|8u);
 wr(F170_PWM,(g&~0x80000000u)|8u|0x80000000u);
 if(rd(F170_PWM+0x44)!=0x109u||rd(F170_PWM+0x48)!=F170_RANGE||rd(F170_PWM+0x50)!=duty||!(rd(F170_PWM)&8u))return -5;
 wr(FAN_CTRL_V168,p&~0x3f01fu);
 return (rd(FAN_CTRL_V168)&0x3f01fu)==0?1:-6;
}
#endif
