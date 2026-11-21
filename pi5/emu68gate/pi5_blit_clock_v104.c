/* SPDX-License-Identifier: GPL-2.0-only */
#include "pi5_blit_clock_v104.h"
/* Original AGA-PISTORM 1.119 core defers BBUSY clearing to the host.
 * Hold at least 64 core CCK after BLTSIZE to avoid racing the guest's
 * post-start interrupt flag setup. Do not clear busy in the write trap. */
uint64_t pi5_blit_min_delay_v104(uint64_t cntfrq, uint32_t cck_per_line) {
    if(!cntfrq || !cck_per_line)return 1u;
    const uint64_t cck_hz=(uint64_t)cck_per_line*UINT64_C(15625);
    const uint64_t ticks=(cntfrq/cck_hz)*UINT64_C(64) +
        (((cntfrq%cck_hz)*UINT64_C(64)+cck_hz-1u)/cck_hz);
    return ticks? ticks:1u;
}
void pi5_blit_note_start_v104(pi5_blit_clock_v104_t *b,uint64_t now){
    if(!b)return;
    b->armed=1u;
    b->started_ticks=now;
    b->started++;
}
int pi5_blit_ready_v104(pi5_blit_clock_v104_t *b,int pending,
    uint64_t now,uint64_t cntfrq,uint32_t cck_per_line){
    if(!b)return 0;
    if(!pending){b->armed=0u;return 0;}
    if(!b->armed){pi5_blit_note_start_v104(b,now);return 0;}
    if((uint64_t)(now-b->started_ticks) <
        pi5_blit_min_delay_v104(cntfrq,cck_per_line))return 0;
    b->armed=0u;
    b->completed++;
    return 1;
}
