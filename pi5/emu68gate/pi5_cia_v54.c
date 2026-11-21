/* SPDX-License-Identifier: MIT */
#include "pi5_cia_v54.h"
static uint8_t port_pins(uint8_t latch,uint8_t dir,uint8_t input) {
    return (uint8_t)((latch & dir) | (input & (uint8_t)~dir));
}
static void overlay(pi5_cia_v54_t *c) {
    /* The OVL pin is pulled high while PA0 is input. When output, PA0
     * drives the line. Clearing PRA before setting DDRA is valid. */
    c->rom_overlay=(uint8_t)((!(c->ddra[0]&1u)) || (c->pra[0]&1u));
}
void pi5_cia_v54_reset(pi5_cia_v54_t *c) {
    if(!c)return;
    for(unsigned n=0;n<2;n++) {
        c->pra[n]=0xffu;c->prb[n]=0xffu;c->ddra[n]=0;c->ddrb[n]=0;
    }
    c->inputs_a=0xffu;c->inputs_b=0xffu;c->rom_overlay=1u;
}
/* Exact byte lanes and chip selection; register index is A8..A11.
 * Restrict Pi5's initial MMIO window to BFxxxx to avoid expansion bus.
 * Hardware may decode a larger A00000..BFFFFF area on some models.
 */
int pi5_cia_v54_decode(uint32_t a,int size,int *chip,unsigned *reg) {
    if(size!=1 || (a&0xff0000u)!=0xbf0000u || !chip || !reg)return 0;
    if((a&1u) && !(a&0x1000u)) { *chip=0; *reg=(a>>8)&15u;return 1; }
    if(!(a&1u) && !(a&0x2000u)) { *chip=1; *reg=(a>>8)&15u;return 1; }
    return 0;
}
void pi5_cia_v54_inputs(pi5_cia_v54_t *c,uint8_t a,uint8_t b){
    if(!c)return;
    c->inputs_a=a;
    c->inputs_b=b;
}
int pi5_cia_v54_read(pi5_cia_v54_t *c,int chip,unsigned reg,uint8_t *v){
    if(!c || !v || (unsigned)chip>1u)return 0;
    switch(reg){
    case 0u:
        *v=port_pins(c->pra[chip],c->ddra[chip],
                chip?c->inputs_b:c->inputs_a);return 1;
    case 1u:
        *v=port_pins(c->prb[chip],c->ddrb[chip],0xffu);return 1;
    case 2u:*v=c->ddra[chip];return 1;
    case 3u:*v=c->ddrb[chip];return 1;
    default:return 0; /* Timers, ICR, keyboard not fabricated */
    }
}
int pi5_cia_v54_write(pi5_cia_v54_t *c,int chip,unsigned reg,uint8_t v){
    if(!c || (unsigned)chip>1u)return 0;
    switch(reg) {
    case 0u:c->pra[chip]=v;break;
    case 1u:c->prb[chip]=v;break;
    case 2u:c->ddra[chip]=v;break;
    case 3u:c->ddrb[chip]=v;break;
    default:return 0;
    }
    if(!chip && (reg==0u || reg==2u))overlay(c);
    return 1;
}
