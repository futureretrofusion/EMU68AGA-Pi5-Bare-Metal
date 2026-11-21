/* SPDX-License-Identifier: GPL-2.0-only
 * Pi5 real timer bridge for deferred AGA 1.119 blitter completion.
 */
#ifndef PI5_BLIT_CLOCK_V104_H
#define PI5_BLIT_CLOCK_V104_H
#include <stdint.h>
typedef struct {
    uint64_t started_ticks;
    uint32_t started;
    uint32_t completed;
    uint8_t armed;
} pi5_blit_clock_v104_t;
uint64_t pi5_blit_min_delay_v104(uint64_t cntfrq, uint32_t cck_per_line);
void pi5_blit_note_start_v104(pi5_blit_clock_v104_t *b, uint64_t now);
int pi5_blit_ready_v104(pi5_blit_clock_v104_t *b,
     int donor_pending, uint64_t now, uint64_t cntfrq, uint32_t cck_per_line);
#endif
