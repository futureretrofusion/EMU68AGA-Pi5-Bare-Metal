/* SPDX-License-Identifier: GPL-2.0-only
 * Pi5 bare-metal CIA-B 8520 port-B output direction and drive control.
 * No changes to Pi3, Pi4 or original AGA chipset code.
 */
#ifndef PI5_CIAB_CONTROL_V108_H
#define PI5_CIAB_CONTROL_V108_H
#include <stdint.h>
#include "pi5_cia_v61.h"
#include "../chipset119/bridge.h"
typedef struct {
    uint32_t writes,prb_writes,ddrb_writes,drive_changes;
    uint32_t event[8],drive[8];
    uint8_t effective,prb_latch,ddrb;
} pi5_ciab_control_v108_t;
int pi5_ciab_control_v108_write(pi5_ciab_control_v108_t *s,
    pi5_cia_v61_t *cia,pi5_aga119_t *aga,unsigned reg,uint8_t value);
#endif
