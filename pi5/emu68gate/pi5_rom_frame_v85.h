/* SPDX-License-Identifier: MIT
 * Pi 5 native JIT ROM return-frame classification, v85.
 * The same 68K subroutine at F81A72 has multiple LEGITIMATE callers:
 *   F81A6C BSR.s F81A72   -> return at F81A6E
 *   F81B6E JSR -276(A6)  -> return at F81B72
 * Historical v75 guard erroneously correlated ALL later F81A72 frames
 * with LAST BSR SP, and aborted after 95th legitimate ROM invocation.
 * This guard never modifies guest RAM, PC, A7, exception or JIT behavior.
 */
#ifndef PI5_ROM_FRAME_V85_H
#define PI5_ROM_FRAME_V85_H
#include <stdint.h>
enum pi5_frame_class_v85 {
    PI5_FRAME_INVALID_V85=0,
    PI5_FRAME_DIRECT_BSR_V85=1,
    PI5_FRAME_INDIRECT_JSR_V85=2,
    PI5_FRAME_OTHER_CALL_V85=3
};
static inline unsigned pi5_frame_classify_v85(
  unsigned stage, int stack_slot_mapped, uint32_t return_word)
{
    if(stage<1u || stage>3u)return PI5_FRAME_OTHER_CALL_V85;
    /* Only flag PROVEN invalid return words / memory. Unrecognized
     * even nonzero returns may be genuine dynamic JSR/BSR callers:
     * their actual PC is for the native CPU to decide, not an
     * outdated diagnostic checkpoint. */
    if(!stack_slot_mapped || return_word==0u ||
       return_word==UINT32_C(0xffffffff) ||
       (return_word&1u))
        return PI5_FRAME_INVALID_V85;
    if(return_word==UINT32_C(0x00f81a6e))
        return PI5_FRAME_DIRECT_BSR_V85;
    if(return_word==UINT32_C(0x00f81b72))
        return PI5_FRAME_INDIRECT_JSR_V85;
    return PI5_FRAME_OTHER_CALL_V85;
}
#endif
