#ifndef PI5_ROM_PATH_V111_H
#define PI5_ROM_PATH_V111_H
#include <stdint.h>
/* Specific original Kickstart 3.1 ROM sites, measured by true unit boundaries */
static inline unsigned pi5_rom_path_v111_site(uint32_t pc) {
    switch(pc) {
    case UINT32_C(0x00fef334): return 0u; /* BNE */
    case UINT32_C(0x00fef336): return 1u; /* BSR to step routine */
    case UINT32_C(0x00fef3c4): return 2u; /* step routine RTS */
    case UINT32_C(0x00fef338): return 3u; /* DBF D2 */
    default:return 4u;
    }
}
#endif
