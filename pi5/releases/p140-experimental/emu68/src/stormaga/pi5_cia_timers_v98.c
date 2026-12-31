/* SPDX-License-Identifier: MIT */
#include "pi5_cia_timers_v98.h"
#define CIA_PAL_HZ UINT64_C(709379)
static uint64_t run_timer(pi5_cia_timers_v98_t *c,unsigned t,uint64_t ticks) {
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
    __atomic_fetch_or(&c->icr_pending,(uint8_t)(1u<<t),__ATOMIC_RELEASE);
    return under;
}
void pi5_cia_timers_v98_reset(pi5_cia_timers_v98_t *c) {
    if(!c)return;
    *c=(pi5_cia_timers_v98_t){0};
    c->count[0]=c->count[1]=UINT16_C(0xffff);
    c->latch[0]=c->latch[1]=UINT16_C(0xffff);
    c->tod_running=1u;
}
void pi5_cia_timers_v98_write(pi5_cia_timers_v98_t *c,unsigned r,uint8_t v) {
    if(!c)return;
    if(r>=4u && r<=7u) {
        unsigned t=(r-4u)/2u;
        if(!(r&1u))c->latch[t]=(uint16_t)((c->latch[t]&0xff00u)|v);
        else c->latch[t]=(uint16_t)((c->latch[t]&0x00ffu)|((uint16_t)v<<8));
        /* MOS 8520 one-shot: writing TxHI loads the latch and starts
         * the counter, even when CRA/CRB START was clear. This is the
         * exact Kickstart FB193E..FB196C startup sequence. */
        if((r&1u) && (c->control[t]&8u)) {
            c->count[t]=c->latch[t];
            c->control[t]|=1u;
        } else if(!(c->control[t]&1u))
            c->count[t]=c->latch[t];
    } else if(r==13u) {
        if(v&0x80u)__atomic_fetch_or(&c->icr_mask,(uint8_t)(v&0x1fu),__ATOMIC_ACQ_REL);
        else __atomic_fetch_and(&c->icr_mask,(uint8_t)~v,__ATOMIC_ACQ_REL);
    } else if(r==14u || r==15u) {
        unsigned t=r-14u;
        uint8_t old=c->control[t];
        c->control[t]=(uint8_t)(v&~0x10u);
        if((v&0x10u)||(!(old&1u)&&(v&1u)))c->count[t]=c->latch[t];
    } else if(r==8u) {c->tod[0]=v;c->tod_running=1u;}
    else if(r==9u) {c->tod[1]=v;c->tod_running=0u;}
    else if(r==10u) {c->tod[2]=v;c->tod_running=0u;}
}
uint8_t pi5_cia_timers_v98_peek(const pi5_cia_timers_v98_t *c,unsigned r) {
    if(!c)return 0xffu;
    switch(r) {
    case 4:return (uint8_t)c->count[0];
    case 5:return (uint8_t)(c->count[0]>>8);
    case 6:return (uint8_t)c->count[1];
    case 7:return (uint8_t)(c->count[1]>>8);
    case 8:return c->tod[0];
    case 9:return c->tod[1];
    case 10:return c->tod[2];
    case 13:{uint8_t pending=__atomic_load_n(&c->icr_pending,__ATOMIC_ACQUIRE);
        return (uint8_t)(pending|((pending&__atomic_load_n(&c->icr_mask,__ATOMIC_ACQUIRE))?0x80u:0u));}
    case 14:return c->control[0];
    case 15:return c->control[1];
    default:return 0xffu;
    }
}
void pi5_cia_timers_v98_advance(pi5_cia_timers_v98_t *c,uint64_t clocks) {
    if(!c || !clocks)return;
    uint64_t ua=(c->control[0]&0x20u)?0u:run_timer(c,0u,clocks);
    const unsigned mb=(c->control[1]>>5u)&3u;
    if(mb==0u) (void)run_timer(c,1u,clocks);
    else if(mb==2u)(void)run_timer(c,1u,ua);
}
void pi5_cia_timers_v98_sync(pi5_cia_timers_v98_t *c,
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
    pi5_cia_timers_v98_advance(c,cycles);
}
/* Amiga MOS 8520 TOD is a 24-bit BINARY event counter, clocked at the
 * external TOD pin: CIA-A by PAL VBlank, not 1/10 sec BCD time. */
void pi5_cia_timers_v98_frames(pi5_cia_timers_v98_t *c,uint32_t frames) {
    if(!c)return;
    if(frames<c->frame_last){c->frame_last=frames;return;}
    const uint32_t delta=frames-c->frame_last;
    c->frame_last=frames;
    if(!c->tod_running || !delta)return;
    uint32_t v=(uint32_t)c->tod[0]|((uint32_t)c->tod[1]<<8)|
               ((uint32_t)c->tod[2]<<16);
    v=(v+delta)&UINT32_C(0x00ffffff);
    c->tod[0]=(uint8_t)v;
    c->tod[1]=(uint8_t)(v>>8);
    c->tod[2]=(uint8_t)(v>>16);
}

/* v118: 8520 ICR is read-to-clear. Snapshot the five source bits and
 * master bit7 BEFORE acknowledging; do not change the mask on read.
 * The Pi5 native MMIO read trap invokes this at the actual guest LDR.
 * All previous shadow/peek users remain side-effect free. */
uint8_t pi5_cia_timers_v118_read(pi5_cia_timers_v98_t *c,unsigned r) {
 if(!c)return 0xffu;
 /* 8520 TOD high read captures the 24-bit counter; low read
    releases it. Internal peeks must never disturb the read latch.
    frame_frac is otherwise unused; bit24 denotes a valid latch. */
 if(r>=8u && r<=10u) {
     if(r==10u && !(c->frame_frac&0x01000000u))
         c->frame_frac=0x01000000u|((uint32_t)c->tod[2]<<16)|
               ((uint32_t)c->tod[1]<<8)|c->tod[0];
     if(c->frame_frac&0x01000000u) {
         uint8_t v=(uint8_t)(c->frame_frac>>((r-8u)*8u));
         if(r==8u)c->frame_frac=0u;
         return v;
     }
 }
 if(r==13u){
     uint8_t pending=__atomic_exchange_n(&c->icr_pending,0u,__ATOMIC_ACQ_REL);
     return (uint8_t)(pending|((pending&__atomic_load_n(&c->icr_mask,__ATOMIC_ACQUIRE))?0x80u:0u));
 }
 return pi5_cia_timers_v98_peek(c,r);
}
