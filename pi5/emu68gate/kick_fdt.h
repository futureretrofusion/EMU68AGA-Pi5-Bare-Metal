/* SPDX-License-Identifier: MIT
 * Minimal bounded FDT chosen/initrd reader for Pi5 only.
 * Runs before MMU transition; caller must verify physical memory range.
 */
#ifndef PI5_KICK_FDT_H
#define PI5_KICK_FDT_H
#include <stdint.h>
#include <stddef.h>
int pi5_fdt_initrd(const void *dtb,uint64_t *start,uint64_t *end);
#endif
