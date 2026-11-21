/* SPDX-License-Identifier: MIT */
#include "pi5_cia_timers_v97.h"
#define CIA_PAL_HZ UINT64_C(709379)
static uint64_t run_timer(pi5_cia_timers_v97_t *c,unsigned t,uint64_t ticks) {
    if(!(c->control[t]&1u) || !ticks)return 0u;
    /* Timer A uses phi2 when bit5=0. Timer B can cascade A underflows
     * when CRB[6:5] is 10. Unconnected CNT edges are not fabricated. */
    uint64_t n=(uint64_t)c->count[t]+1u;
    if(ticks<n) {c->count[t]-=(uint16_t)ticks;return 0u;}
    ticks-=n;
    uint64_t under=1u;
    const uint64_t period=(uint64_t)c->latch[t]+1u;
    if(c->control[t]&8u) {
        c->control[t]&=(uint8_t)~1u;
        c->count[t]=c->latch[t];
    } else {
        under+=ticks/period;
        c->count[t]=(uint16_t)(c->latch[t]-(ticks%period));
    }
    c->underflows[t]+=under;
    c->icr_pending|=(uint8_t)(1u<<t);
    return under;
}
void pi5_cia_timers_v97_reset(pi5_cia_timers_v97_t *c) {
    if(!c)return;
    *c=(pi5_cia_timers_v97_t){0};
    c->count[0]=c->count[1]=UINT16_C(0xffff);
    c->latch[0]=c->latch[1]=UINT16_C(0xffff);
}
void pi5_cia_timers_v97_write(pi5_cia_timers_v97_t *c,unsigned r,uint8_t v) {
    if(!c)return;
    if(r>=4u && r<=7u) {
        unsigned t=(r-4u)/2u;
        if(!(r&1u))c->latch[t]=(uint16_t)((c->latch[t]&0xff00u)|v);
        else c->latch[t]=(uint16_t)((c->latch[t]&0x00ffu)|((uint16_t)v<<8));
        if(!(c->control[t]&1u))c->count[t]=c->latch[t];
    } else if(r==13u) {
        if(v&0x80u)c->icr_mask|=(uint8_t)(v&0x1fu);
        else c->icr_mask&=(uint8_t)~v;
    } else if(r==14u || r==15u) {
        unsigned t=r-14u;
        uint8_t old=c->control[t];
        c->control[t]=(uint8_t)(v&~0x10u);
        if((v&0x10u)||(!(old&1u)&&(v&1u)))c->count[t]=c->latch[t];
    } else if(r==8u) c->tod_tenths=v%10u;
    else if(r==9u) c->tod[0]=v;
    else if(r==10u) c->tod[1]=v;
}
uint8_t pi5_cia_timers_v97_peek(const pi5_cia_timers_v97_t *c,unsigned r) {
    if(!c)return 0xffu;
    switch(r) {
    case 4:return (uint8_t)c->count[0];
    case 5:return (uint8_t)(c->count[0]>>8);
    case 6:return (uint8_t)c->count[1];
    case 7:return (uint8_t)(c->count[1]>>8);
    case 8:return c->tod_tenths;
    case 9:return c->tod[0];
    case 10:return c->tod[1];
    case 13:return (uint8_t)(c->icr_pending|
                           ((c->icr_pending&c->icr_mask)?0x80u:0u));
    case 14:return c->control[0];
    case 15:return c->control[1];
    default:return 0xffu;
    }
}
void pi5_cia_timers_v97_advance(pi5_cia_timers_v97_t *c,uint64_t clocks) {
    if(!c || !clocks)return;
    uint64_t ua=(c->control[0]&0x20u)?0u:run_timer(c,0u,clocks);
    const unsigned mb=(c->control[1]>>5u)&3u;
    if(mb==0u) (void)run_timer(c,1u,clocks);
    else if(mb==2u)(void)run_timer(c,1u,ua);
}
void pi5_cia_timers_v97_sync(pi5_cia_timers_v97_t *c,
                               uint64_t now,uint64_t frq) {
    if(!c || !frq)return;
    if(!c->initialized) {c->initialized=1;c->counter_last=now;return;}
    if(now<c->counter_last) {c->counter_last=now;c->counter_rem=0;return;}
    const uint64_t delta=now-c->counter_last;
    c->counter_last=now;
    uint64_t cycles=(delta/frq)*CIA_PAL_HZ;
    const uint64_t partial=(delta%frq)*CIA_PAL_HZ+c->counter_rem;
    cycles+=partial/frq;
    c->counter_rem=partial%frq;
    pi5_cia_timers_v97_advance(c,cycles);
}
static uint8_t bcd_next(uint8_t v,uint8_t max) {
    unsigned n=(unsigned)(v>>4)*10u+(v&15u);
    n=(n+1u)%max;
    return (uint8_t)(((n/10u)<<4)|(n%10u));
}
void pi5_cia_timers_v97_frames(pi5_cia_timers_v97_t *c,uint32_t frames) {
    if(!c)return;
    if(frames<c->frame_last){c->frame_last=frames;return;}
    const uint32_t delta=frames-c->frame_last;
    c->frame_last=frames;
    uint32_t tenth=(c->frame_frac+delta)/5u;
    c->frame_frac=(c->frame_frac+delta)%5u;
    while(tenth--) {
        if(++c->tod_tenths>=10u) {
            c->tod_tenths=0u;
            uint8_t last=c->tod[0];
            c->tod[0]=bcd_next(last,60u);
            if(last==0x59u)c->tod[1]=bcd_next(c->tod[1],60u);
        }
    }
}
