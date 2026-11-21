/* Pi5 only, GPL-2.0-only: authentic CIA-B 8520 A/B IRQ bridge.
 * Separate CIAB counters from CIAA and forward to Paula EXTER level 6.
 * No synthetic periodic source, only 8520 masked underflow transitions. */
#ifndef PI5_CIAB_IRQ_V112_H
#define PI5_CIAB_IRQ_V112_H
#include <stdint.h>
#include "pi5_cia_timers_v98.h"
#include "pi5_cia_irq_v106.h"
typedef struct {
    pi5_cia_timers_v98_t timers;
    pi5_cia_irq_v106_t events;
    uint32_t lines;
} pi5_ciab_irq_v112_t;
void pi5_ciab_irq_v112_reset(pi5_ciab_irq_v112_t *);
void pi5_ciab_irq_v112_sync(pi5_ciab_irq_v112_t *,uint64_t now,uint64_t freq);
void pi5_ciab_irq_v112_hsync(pi5_ciab_irq_v112_t *);
void pi5_ciab_irq_v112_write(pi5_ciab_irq_v112_t *,unsigned reg,uint8_t value);
uint8_t pi5_ciab_irq_v112_peek(const pi5_ciab_irq_v112_t *,unsigned reg);
int pi5_ciab_irq_v112_poll(pi5_ciab_irq_v112_t *);
#endif
