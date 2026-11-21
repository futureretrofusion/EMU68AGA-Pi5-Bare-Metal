/* SPDX-License-Identifier: MIT
 * Pi5 68K guest stack guard: only inspect memory mapped on the ARM BE
 * side. Original v75 guard incorrectly assumed all return frames were
 * in the first 2 MiB (Chip RAM); v83 hardware uses A7=$080032F8 in
 * genuine 320 MiB guest Fast RAM. Never return sentinel FFFFFFFF for
 * a genuinely mapped Fast RAM return word.
 */
#ifndef PI5_GUEST_STACK_V84_H
#define PI5_GUEST_STACK_V84_H
#include <stdint.h>
static inline int pi5_guest_stack_u32_mapped_v84(
  uint32_t addr,uint32_t real_fast_bytes)
{
    if(addr&3u)return 0;
    if(addr<=UINT32_C(0x001ffffc))return 1;
    if(real_fast_bytes!=UINT32_C(320u<<20) &&
       real_fast_bytes!=UINT32_C(256u<<20) &&
       real_fast_bytes!=UINT32_C(192u<<20) &&
       real_fast_bytes!=UINT32_C(128u<<20))return 0;
    if(addr<UINT32_C(0x08000000))return 0;
    return addr-UINT32_C(0x08000000)<=real_fast_bytes-4u;
}
#endif
