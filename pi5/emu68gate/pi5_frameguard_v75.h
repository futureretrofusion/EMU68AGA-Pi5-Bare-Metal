/* SPDX-License-Identifier: MIT
 * Pi5 native EMU68 Kickstart return-frame invariant, shared by the
 * physical AArch64 loop and deterministic host validation tests.
 * No guest RAM writes or instruction emulation.
 */
#ifndef PI5_FRAMEGUARD_V75_H
#define PI5_FRAMEGUARD_V75_H
#include <stdint.h>
static inline int pi5_native_bad_return_frame_v75(
    unsigned stage, uint32_t live_sp, uint32_t expected_return_sp,
    uint32_t live_return)
{
    if(stage<1u || stage>3u) return 0;
    const uint32_t return_sp=(stage==2u)?
                              live_sp+4u:live_sp;
    return return_sp!=expected_return_sp ||
           live_return!=UINT32_C(0x00f81a6e);
}
#endif
