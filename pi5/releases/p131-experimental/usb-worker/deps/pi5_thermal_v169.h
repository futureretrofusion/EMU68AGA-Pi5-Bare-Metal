/* SPDX-License-Identifier: MIT
 * Read-only firmware monitoring; one outstanding property message.
 * Never retry a timed-out in-flight buffer or write clock settings.
 */
#ifndef PI5_THERMAL_V169_H
#define PI5_THERMAL_V169_H
#include <stdint.h>
static const uint32_t thermal_tags_v169[4]={0x30006,0x30002,0x30047,0x30046};
static inline void thermal_build_v169(volatile uint32_t *p,unsigned n){
 unsigned short_tag=n==3;
 p[0]=short_tag?28:32;p[1]=0;p[2]=thermal_tags_v169[n];
 p[3]=short_tag?4:8;p[4]=4;
 p[5]=short_tag?0xffffu:(n==0?0u:3u);p[6]=0;p[7]=0;
}
static inline int thermal_decode_v169(const volatile uint32_t *p,unsigned n,uint32_t *v){
 unsigned short_tag=n==3;
 if(p[1]!=0x80000000u || p[2]!=thermal_tags_v169[n] ||
    p[3]!=(short_tag?4u:8u) || p[4]!=(short_tag?0x80000004u:0x80000008u))return 0;
 if(!short_tag && p[5]!=(n==0?0u:3u))return 0;
 uint32_t x=p[short_tag?5:6];
 if(n==0 && (x==0 || x>150000u))return 0;
 if((n==1||n==2)&&(x<100000000u||x>4000000000u))return 0;
 *v=x;return 1;
}
#endif
