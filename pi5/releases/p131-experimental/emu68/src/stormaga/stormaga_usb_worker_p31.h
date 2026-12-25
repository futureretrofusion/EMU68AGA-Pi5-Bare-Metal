/* P31 separate LE CPU1 USB xHCI mouse host. */
#ifndef FRF_STORMAGA_USB_WORKER_P31_H
#define FRF_STORMAGA_USB_WORKER_P31_H
#include "stormaga_pi5_usb_ingress.h"
int frf_usb_p31_launch(void);
int frf_usb_p31_started(void);
int frf_usb_p31_status(void);
volatile pi5_usb_ring_v130_t *frf_usb_p31_ring(void);
volatile uint8_t *frf_usb_p127_midi(void);   /* P127: NULL until the worker runs */
#endif
