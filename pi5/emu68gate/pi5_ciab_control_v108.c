/* SPDX-License-Identifier: GPL-2.0-only */
#include "pi5_ciab_control_v108.h"
/* REAL CIA 8520: PRB *latch* is not the same as the port *pins*.
 * Pins with DDRB=0 remain inputs pulled high, and cannot select a
 * drive or assert /MTR. Applying raw PRB writes to the drive before
 * DDRB was configured caused premature /SEL0 edges, so the motor
 * ON transition was lost when Kickstart subsequently wrote DDRB.
 */
int pi5_ciab_control_v108_write(pi5_ciab_control_v108_t *s,
   pi5_cia_v61_t *cia,pi5_aga119_t *aga,unsigned reg,uint8_t value) {
    if(!s || !cia || !aga || !aga->core || reg>3u)return 0;
    if(!pi5_cia_v61_write(cia,1,reg,value))return 0;
    if(reg==1u || reg==3u) {
        uint8_t eff=0xffu;
        if(!pi5_cia_v61_read(cia,1,1,&eff))return 0;
        const uint8_t was=s->effective;
        /* All pins default high on reset (ddrb=0).  Include first
         * transition correctly; don't invent a SELECT edge. */
        s->effective=eff;
        pi5_aga119_ciab_prb(aga,eff);
        if(reg==1u)s->prb_writes++;
        else s->ddrb_writes++;
        if(s->writes && eff!=was)s->drive_changes++;
        s->prb_latch=cia->prb[1];
        s->ddrb=cia->ddrb[1];
        const unsigned slot=s->writes&7u;
        s->event[slot]=((uint32_t)reg<<24) |
            ((uint32_t)value<<16) | ((uint32_t)eff<<8) | (uint32_t)s->ddrb;
        s->drive[slot]=((uint32_t)s->prb_latch<<24) |
            ((uint32_t)s->ddrb<<16) | ((uint32_t)eff<<8) |
            (uint32_t)(s->drive_changes&255u);
        s->writes++;
    }
    return 1;
}
