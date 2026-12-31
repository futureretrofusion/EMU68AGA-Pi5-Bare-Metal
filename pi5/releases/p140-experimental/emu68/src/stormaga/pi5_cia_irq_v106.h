/* Pi5-only CIA-A Timer -> genuine Paula PORTS interrupt glue. GPL-2.0-only.
 * Pending flags and timer clocks are supplied by the real 8520 model.
 * This is an event edge bridge, not a synthetic periodic interrupt. */
#ifndef PI5_CIA_IRQ_V106_H
#define PI5_CIA_IRQ_V106_H
#include <stdint.h>
#include "pi5_cia_timers_v98.h"
typedef struct {
  uint64_t last_underflows[2];
  uint32_t emitted;
  uint8_t prior_masked_pending;
} pi5_cia_irq_v106_t;
int pi5_cia_irq_v106_poll(pi5_cia_irq_v106_t *out,
                          const pi5_cia_timers_v98_t *cia);
#endif
