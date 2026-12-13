#ifndef FRF_STORMAGA_CIA_H
#define FRF_STORMAGA_CIA_H
#include <stdint.h>
#include "pi5_cia_v60.h"
#include "pi5_cia_timers_v98.h"
#include "pi5_cia_irq_v106.h"
typedef struct {
    pi5_cia_v60_t ports;
    pi5_cia_timers_v98_t timer[2];
    pi5_cia_irq_v106_t edges[2];
    uint32_t frac;
    uint32_t lines,frames;
    uint8_t keyboard_sdr,keyboard_waiting,keyboard_high;
    uint32_t keyboard_events,keyboard_acks,keyboard_icr_reads;
    uint8_t keyboard_last_raw;
} frf_stormaga_cia_t;
void frf_stormaga_cia_reset(frf_stormaga_cia_t *c);
int frf_stormaga_cia_read(frf_stormaga_cia_t *c,uint32_t address,
                         unsigned bytes,uint32_t *value);
int frf_stormaga_cia_write(frf_stormaga_cia_t *c,uint32_t address,
                          unsigned bytes,uint32_t value);
void frf_stormaga_cia_line(frf_stormaga_cia_t *c);
uint8_t frf_stormaga_cia_poll_irqs(frf_stormaga_cia_t *c);
/* Return 1 if a real RP1 key can be accepted; 0 leaves FIFO unconsumed.
 * One serial key at a time, honoring CIA-A CRA bit6 high/low handshake. */
int frf_stormaga_cia_usb_key(frf_stormaga_cia_t *c,uint8_t raw);
#endif
