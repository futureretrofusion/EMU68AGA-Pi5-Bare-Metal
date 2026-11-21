/* SPDX-License-Identifier: MIT
 * v88 native Kickstart: only execute 68K code in actual mapped regions.
 * Earlier standalone runtime mistakenly rejected ALL non-ROM/non-Chip
 * PC, preventing any Kickstart/AmigaOS resident code in actual Fast RAM.
 */
#ifndef PI5_GUEST_EXEC_V88_H
#define PI5_GUEST_EXEC_V88_H
#include <stdint.h>
static inline int pi5_guest_pc_mapped_v88(uint32_t pc,uint32_t fast_bytes){
    if(!pc || (pc&1u))return 0;
    if(pc<UINT32_C(0x00200000))return 1;           /* real Chip 2MiB */
    if(pc>=UINT32_C(0x00c00000) && pc<UINT32_C(0x00c80000))
        return 1;                                 /* real Slow 512KiB */
    if((pc>=UINT32_C(0x00e00000) && pc<UINT32_C(0x00e80000)) ||
       (pc>=UINT32_C(0x00f80000) && pc<UINT32_C(0x01000000)))
        return 1;                                 /* real ROM E0/F8 */
    if((fast_bytes==UINT32_C(320u<<20) ||
        fast_bytes==UINT32_C(256u<<20) ||
        fast_bytes==UINT32_C(192u<<20) ||
        fast_bytes==UINT32_C(128u<<20)) &&
       pc>=UINT32_C(0x08000000) &&
       (pc-UINT32_C(0x08000000))<fast_bytes)
        return 1;                                 /* firmware-backed Fast */
    return 0;
}
#endif
