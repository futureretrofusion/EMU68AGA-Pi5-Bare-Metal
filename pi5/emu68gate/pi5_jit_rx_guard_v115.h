/* SPDX-License-Identifier: MIT
 * Strict Pi5 native JIT RX dispatch target bounds.
 * Not a guest-PC fallback, repair, or relaxed tag-masking policy.
 */
#ifndef PI5_JIT_RX_GUARD_V115_H
#define PI5_JIT_RX_GUARD_V115_H
#include <stdint.h>
static inline int pi5_v115_rx_target_ok(uintptr_t target) {
    return target >= UINT64_C(0x1020000000) &&
           target < UINT64_C(0x1020200000) &&
           (target & 3u) == 0u;
}
#endif
