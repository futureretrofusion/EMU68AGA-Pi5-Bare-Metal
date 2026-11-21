/* SPDX-License-Identifier: MIT
 * Pi5 v89 synchronous virtual AGA custom-register write ABI.
 *
 * Guest 68K custom DFF000..DFF1FF is mapped AArch64 READ-ONLY.
 * Every native A64 store then causes a stage-1 L3 permission abort,
 * allowing the real PiStormAGA donor to receive EVERY write, including
 * repeated identical writes to DSKLEN required for disk DMA.
 *
 * All host-visible writes go through the native MMIO adapter; the
 * firmware-owned ROM/initrd and Amiga Chip/Fast RAM are not spoofed.
 */
#ifndef PI5_AGA_SYNC_MMIO_V89_H
#define PI5_AGA_SYNC_MMIO_V89_H
#include <stdint.h>
typedef struct {
    uint32_t addr;
    uint32_t value;
    unsigned size;
    unsigned writeback;
    unsigned base_reg;
    uint64_t new_base;
} pi5_custom_write_v89_t;
int pi5_custom_decode_v89(uint32_t ins,uint64_t esr,uint64_t far,
                          const uint64_t regs[31],
                          pi5_custom_write_v89_t *cmd);
#ifndef PI5_CUSTOM_HOST_TEST
int pi5_custom_emulate_v89(uint64_t esr,uint64_t far,uint64_t elr,
                           uint64_t regs[31]);
/* C ABI from the live PiStormAGA 1.119 engine: no arbitrary MMIO. */
int pi5_live_custom_write_v89(uint32_t addr,unsigned size,uint32_t value);
#endif
#endif
