/* SPDX-License-Identifier: GPL-2.0-only
 * Emu68 Pi5 / StormAGA P28: deferred Paula blitter completion.
 * Reuses the donor's EXISTING blitter state and IRQ source.
 * No guest JIT/pacing/bitplane register changes.
 */
#ifndef FRF_STORMAGA_BLITTER_SERVICE_V28_H
#define FRF_STORMAGA_BLITTER_SERVICE_V28_H
#include <stdint.h>
#include "aga/chipset.h"

typedef struct frf_stormaga_blitter_service_v28 {
    uint64_t first_seen;
    uint32_t arms;
    uint32_t completed;
    uint8_t armed;
} frf_stormaga_blitter_service_v28_t;

/* Called from fast host/CPU2 scheduler, independent of 50Hz PAL frames.
 * A 20us floor prevents blit IRQ from firing inside BLTSIZE and racing with
 * the guest software that arms its completion handler after the write.
 * The result is a status, never an artificial AGA register write.
 */
static inline int frf_stormaga_blitter_tick_v28(
    frf_stormaga_blitter_service_v28_t *s,
    aga_t *aga,uint64_t now,uint64_t delay_ticks)
{
    if(!s||!aga)return 0;
    if(!aga_blit_pending(aga)){
        s->armed=0;
        return 0;
    }
    if(!s->armed){
        s->first_seen=now;
        s->armed=1;
        ++s->arms;
        return 0;
    }
    if(now-s->first_seen<delay_ticks)return 0;
    s->armed=0;
    /* Donor function clears BBUSY and raises INTF_BLIT with the correct
     * Paula and Copper wake-up semantics. Never clear BBUSY directly. */
    aga_blit_complete(aga);
    ++s->completed;
    return 1;
}
#endif
