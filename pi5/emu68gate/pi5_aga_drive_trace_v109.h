/* GPL-2.0-only: Pi5 standalone diagnostic of ACTUAL donor floppy state.
 * This is read-only; it must never synthesize readiness or motor state. */
#ifndef PI5_AGA_DRIVE_TRACE_V109_H
#define PI5_AGA_DRIVE_TRACE_V109_H
#include <stdint.h>
#include "aga/chipset.h"
/* byte3 CIA-A read shadow, byte2 flags
 * bit0 inserted, 1 motor, 2 disk-change, 3 write-protected,
 * 4 track-zero, 5 selected, byte1 cylinder, byte0 actual CIAB pins */
uint32_t pi5_aga_drive_trace_v109(const aga_t *a,uint8_t ciaa_pin);
#endif
