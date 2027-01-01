/* SPDX-License-Identifier: MIT
 * VideoCore DISPSTATX ABI: frame counter bits 17:12, beam bits 11:0.
 * One transition per 20 ms, independently of 68k interrupt state.
 */
#ifndef FRF_PI5_HVS_CLOCK_P45_H
#define FRF_PI5_HVS_CLOCK_P45_H
#include <stdint.h>
static inline uint32_t frf_p45_hvs_status(uint64_t ticks,uint64_t freq,unsigned height) {
    if(freq<50u||!height||height>4095u)return 0u;
    const uint64_t period=freq/50u;
    const uint64_t frame=ticks/period;
    const uint64_t within=ticks%period;
    /* Retain four PAL-line-equivalents of exact height for the
     * original driver's equality-based vertical blank wait. */
    const uint64_t active=(period*308u)/312u;
    const uint32_t beam=within>=active?height:
        (uint32_t)((within*(uint64_t)height)/active);
    return ((uint32_t)(frame&63u)<<12u)|beam;
}
#endif
