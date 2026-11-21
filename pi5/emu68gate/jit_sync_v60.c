/* SPDX-License-Identifier: MIT */
#include "jit_sync.h"
#include <stdint.h>

/* ARMv8-A self-modifying code sequence from Arm architecture guidance.
 * Pi5 target: cache-line sizes from CTR_EL0, no legacy Pi3/4 assumptions.
 * When code is reached from another core, caller must perform appropriate
 * core synchronization and must not modify an in-flight translation.
 *
 * This layer is NOT a replacement for Emu68's 68K code identity/epoch/MMIO
 * invalidation; it only makes already-emitted AArch64 bytes executable.
 */
int pi5_jit_sync_aliases(const void *writer, const void *executable, size_t length)
{
    uintptr_t wp = (uintptr_t)writer, xp = (uintptr_t)executable;
    if (length == 0u) return 0;
    if (wp == 0u || xp == 0u ||
        length > UINTPTR_MAX - wp || length > UINTPTR_MAX - xp) return -1;
    if ((wp & 4095u) != (xp & 4095u)) return -2;

    uintptr_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uintptr_t dline = (uintptr_t)4 << ((ctr >> 16) & 15u);
    uintptr_t iline = (uintptr_t)4 << (ctr & 15u);
    uintptr_t wend = wp + length, xend = xp + length;

    /* Complete code stores, clean the writable alias to Point of Unification. */
    __asm__ volatile("dsb ishst" ::: "memory");
    for (uintptr_t a = wp & ~(dline - 1u); a < wend;) {
        __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
        if (a > UINTPTR_MAX - dline) break;
        a += dline;
    }
    __asm__ volatile("dsb ish" ::: "memory");

    /* Invalidate the executable alias's I-cache lines, not writer's VA. */
    for (uintptr_t a = xp & ~(iline - 1u); a < xend;) {
        __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
        if (a > UINTPTR_MAX - iline) break;
        a += iline;
    }
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("isb" ::: "memory");

    /* v0.41 controlled A/B: an additional local full-I-cache
     * invalidation AFTER standard alias DC CVAU/IC IVAU publication.
     * Only this policy changes relative to v0.40. Single-core Pi5;
     * this does not invalidate another PE's I-cache.
     */
    __asm__ volatile("dsb ish\nic iallu\ndsb ish\nisb"
                     ::: "memory");
    return 0;
}
int pi5_jit_sync_code(void *start, size_t length)
{
    return pi5_jit_sync_aliases(start, start, length);
}
