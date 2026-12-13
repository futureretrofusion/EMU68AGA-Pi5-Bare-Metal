/* SPDX-License-Identifier: MIT
 * Pi5 virtual AGA beam projection, native 50Hz x 312-line clock.
 * Pure arithmetic. The CPU JIT and the chipset clocks are NOT throttled.
 */
#ifndef FRF_STORMAGA_BEAM_V24_H
#define FRF_STORMAGA_BEAM_V24_H
#include <stdint.h>
#define FRF_BEAM_LINES_PER_SECOND_V24 UINT64_C(15600)
static inline uint32_t frf_beam_cck_v24(uint64_t now,uint64_t line_start,
                                        uint32_t frequency,uint32_t clocks) {
    if(!frequency || clocks<2u || clocks>4096u || now<=line_start)return 0;
    const uint64_t elapsed=now-line_start;
    const uint64_t rate=FRF_BEAM_LINES_PER_SECOND_V24;
    const uint64_t ticks_per_line=((uint64_t)frequency+rate-1u)/rate;
    if(!ticks_per_line || elapsed>=ticks_per_line)return clocks-1u;
    const uint64_t multiplier=rate*(uint64_t)clocks;
    if(elapsed>UINT64_MAX/multiplier)return clocks-1u;
    uint64_t cck=(elapsed*multiplier)/(uint64_t)frequency;
    if(cck>=clocks)cck=clocks-1u;
    return (uint32_t)cck;
}
static inline int frf_beam_seq_valid_v24(uint32_t before,uint32_t after) {
    return !(before&1u) && before==after;
}
#endif
