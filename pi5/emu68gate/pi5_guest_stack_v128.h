/* SPDX-License-Identifier: MIT
 * Pi5 v1.28: REAL 680x0 return stack frame alignment, independent
 * of the old v84 debug helper that assumed A7 mod 4 == 0.
 * On 68K a 32-bit stack return is legal at every even 16-bit aligned
 * address; A7+2 is legal. The report-only checker must not stop the JIT
 * simply because such a frame violates ARM-oriented 4-byte alignment.
 */
#ifndef PI5_GUEST_STACK_V128_H
#define PI5_GUEST_STACK_V128_H
#include <stdint.h>
#include <stddef.h>
static inline int pi5_guest_stack_even_u32_mapped_v128(
   uint32_t addr,uint32_t real_fast_bytes)
{
    if(addr&1u)return 0;
    if(addr<=UINT32_C(0x001ffffc))return 1;
    if(real_fast_bytes!=UINT32_C(320u<<20) &&
       real_fast_bytes!=UINT32_C(256u<<20) &&
       real_fast_bytes!=UINT32_C(192u<<20) &&
       real_fast_bytes!=UINT32_C(128u<<20))return 0;
    if(addr<UINT32_C(0x08000000))return 0;
    return addr-UINT32_C(0x08000000)<=real_fast_bytes-4u;
}
static inline uint32_t pi5_guest_stack_even_read_be32_v128(uintptr_t va)
{
    /* Explicit byte reads work for both A7 mod4 = 0 and = 2. 
     * Avoid an unaligned ARM LDR under the Pi5 strict-align build,
     * and avoid compiler endianness assumptions.
     * Guest VA=0 uses the original low-RAM instruction-only read
     * from pi5_guest_load_be32_v75() in the caller instead.
     */
    const volatile uint8_t *b=(const volatile uint8_t *)(uintptr_t)va;
    return ((uint32_t)b[0]<<24)|((uint32_t)b[1]<<16)|
           ((uint32_t)b[2]<<8)|(uint32_t)b[3];
}
#endif
