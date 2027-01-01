/* SPDX-License-Identifier: MPL-2.0
 * Pi5 P25 CPU-owned "first strange guest dispatch" flight recorder.
 * Observational only: no JIT translator or chipset logic changes.
 */
#ifndef FRF_PI5_GUEST_TRACE_P25_H
#define FRF_PI5_GUEST_TRACE_P25_H
#include <stdint.h>
typedef struct frf_trace_p25 {
    uint32_t dispatches;
    uint32_t last_guest_pc;
    uint32_t first_from;
    uint32_t first_to;
    uint32_t first_seq;
    uint32_t rom_exits;
    uint32_t last_rom_exit_from;
    uint32_t last_rom_exit_to;
} frf_trace_p25_t;
static inline void frf_p25_trace_dispatch(volatile frf_trace_p25_t *t,
                                           uint32_t new_pc) {
    const uint32_t old=t->last_guest_pc;
    const uint32_t n=t->dispatches+1u;
    t->dispatches=n;
    if (!t->first_seq && new_pc>=UINT32_C(0x00800000) &&
         new_pc<UINT32_C(0x00900000)) {
        t->first_from=old;
        t->first_to=new_pc;
        t->first_seq=n;
    }
    if(old>=UINT32_C(0x00f80000) && old<UINT32_C(0x01000000) &&
       new_pc<UINT32_C(0x00f80000)) {
        t->rom_exits++;
        t->last_rom_exit_from=old;
        t->last_rom_exit_to=new_pc;
    }
    t->last_guest_pc=new_pc;
}
#endif
