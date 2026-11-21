/* Pi5-only read-only floppy telemetry and Paula IRQ bridge.
 * Original AGA 1.119 donor remains unmodified; GPL-2.0-only. */
#ifndef PI5_AGA_PROBE_V106_H
#define PI5_AGA_PROBE_V106_H
#include <stdint.h>
#include "aga/chipset.h"
void pi5_aga_irq_raise_ports_v106(aga_t *core);
void pi5_aga_disk_probe_v106(const aga_t *core,uint32_t *packed,uint32_t *left);
#endif
