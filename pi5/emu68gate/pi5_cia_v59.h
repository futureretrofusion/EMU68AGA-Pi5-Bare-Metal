/* SPDX-License-Identifier: MIT
 * Pi 5 virtual 8520 CIA decode and early port A/overlay state.
 * Deliberately no implementation of timers/ICR; unsupported reads fail.
 */
#ifndef PI5_CIA_V44_H
#define PI5_CIA_V44_H
#include <stdint.h>
typedef struct {
    uint8_t pra[2], prb[2], ddra[2], ddrb[2];
    uint8_t inputs_a, inputs_b;
    uint8_t rom_overlay; /* 1 at reset, zero once CIA-A PA0 drives low */
} pi5_cia_v59_t;
void pi5_cia_v59_reset(pi5_cia_v59_t *c);
int pi5_cia_v59_decode(uint32_t addr,int size,int *chip,unsigned *reg);
void pi5_cia_v59_inputs(pi5_cia_v59_t *c,uint8_t a,uint8_t b);
int pi5_cia_v59_read(pi5_cia_v59_t *c,int chip,unsigned reg,uint8_t *value);
int pi5_cia_v59_write(pi5_cia_v59_t *c,int chip,unsigned reg,uint8_t value);
#endif
