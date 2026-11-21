/* SPDX-License-Identifier: MIT
 * Pi5 v1.24 *DIAGNOSTIC ONLY*: one exact ARM64 ROM-write probe.
 * Screenshot v1.23: ESR=0x9600004F, FAR=$F80000,
 * ELR=0x102001A1D4; RX/RW opcode 0x790000C4 = STRH W4,[X6].
 * One-shot prevents a blanket ROM-write bypass masking bad JIT state.
 */
#ifndef PI5_ROM_WRITE_V124_H
#define PI5_ROM_WRITE_V124_H
#include <stdint.h>
typedef struct {
    uint64_t address;
    uint32_t value;
    uint32_t guest_pc;
} pi5_rom_write_v124_t;
static inline int pi5_rom_write_decode_v124(
    uint32_t ins, uint64_t esr,uint64_t far,uint64_t elr,
    const uint64_t regs[31],pi5_rom_write_v124_t *out)
{
    if(!regs || !out || ins!=UINT32_C(0x790000c4) ||
       esr!=UINT64_C(0x9600004f) ||
       far!=UINT64_C(0x00f80000) ||
       elr<UINT64_C(0x1020000000) ||
       elr>=UINT64_C(0x1020200000)-4u ||
       (elr&3u)!=0u ||
       regs[6]!=far)
        return 0;
    out->address=far;
    out->value=(uint16_t)regs[4];
    out->guest_pc=(uint32_t)regs[18];
    return 1;
}
#endif
