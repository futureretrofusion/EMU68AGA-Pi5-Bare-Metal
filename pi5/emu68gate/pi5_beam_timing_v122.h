/* SPDX-License-Identifier: MIT
 * Pi5 live hardware-timed VHPOSR: aga_run_line leaves hpos=0.
 */
#ifndef PI5_BEAM_TIMING_V122_H
#define PI5_BEAM_TIMING_V122_H
#include <stdint.h>
static inline uint32_t pi5_beam_cck_from_deadline_v122(uint64_t now,
   uint64_t deadline,uint64_t period,uint32_t clocks) {
    if(!period||clocks<2u)return 0u;
    uint64_t start=deadline>=period?deadline-period:0u;
    if(now<=start)return 0u;
    uint64_t elapsed=now-start;
    if(elapsed>=period)return clocks-1u;
    uint32_t cck=(period<=UINT64_MAX/(uint64_t)clocks) ?
        (uint32_t)((elapsed*(uint64_t)clocks)/period) :
        (uint32_t)(elapsed/(period/clocks));
    return cck<clocks?cck:clocks-1u;
}
#endif
