/* SPDX-License-Identifier: MIT
 * Pi5-only clock-driven 8520 CIA counter model. No Pi3/Pi4 changes.
 * 709379 Hz PAL E clock. MMIO shadow adapter lives in be_payload_v98.c.
 */
#ifndef PI5_CIA_TIMERS_V98_H
#define PI5_CIA_TIMERS_V98_H
#include <stdint.h>
typedef struct {
    uint16_t latch[2],count[2];
    uint8_t control[2],icr_mask,icr_pending;
    uint8_t tod[3],tod_running;
    uint64_t counter_last,counter_rem;
    uint32_t frame_last,frame_frac;
    uint64_t underflows[2];
    uint8_t initialized;
} pi5_cia_timers_v98_t;
void pi5_cia_timers_v98_reset(pi5_cia_timers_v98_t *);
void pi5_cia_timers_v98_write(pi5_cia_timers_v98_t *, unsigned reg, uint8_t val);
uint8_t pi5_cia_timers_v98_peek(const pi5_cia_timers_v98_t *, unsigned reg);
void pi5_cia_timers_v98_advance(pi5_cia_timers_v98_t *, uint64_t cia_clocks);
void pi5_cia_timers_v98_sync(pi5_cia_timers_v98_t *,uint64_t arm_ticks,uint64_t arm_hz);
void pi5_cia_timers_v98_frames(pi5_cia_timers_v98_t *,uint32_t pal_frames);
uint8_t pi5_cia_timers_v118_read(pi5_cia_timers_v98_t *, unsigned reg);
#endif
