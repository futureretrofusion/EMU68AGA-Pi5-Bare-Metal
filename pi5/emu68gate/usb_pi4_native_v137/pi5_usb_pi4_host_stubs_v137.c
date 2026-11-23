/* SPDX-License-Identifier: MIT
 * Native USB-only support; no Amiga-side Poseidon, Circle or Linux.
 * All diagnostics are published to firmware-visible CPU RAM status.
 */
#include <stdint.h>
#include <stddef.h>
#include "frf_xhci_probe.h"
volatile uint32_t frf_sdlog_xhci_stage;
volatile uint32_t frf_sdlog_xhci_error;
void frf_services_usb_backend_state(uint32_t state) {(void)state;}
void frf_native_usb_pad_release(void){}
int frf_usb_boot_cpu1_scan(void){return 0;}
int frf_usb_boot_cpu1_load(uint32_t i,void*d,uint32_t n){
    (void)i;(void)d;(void)n;return 0;
}
void frf_usb_boot_clear(void){}
uint64_t frf_timebase_hz(void){
    uint64_t hz;
    __asm__ volatile("mrs %0,cntfrq_el0":"=r"(hz));
    return hz;
}
void *memcpy(void *dest,const void *src,size_t n){
  uint8_t*d=(uint8_t*)dest;const uint8_t*s=(const uint8_t*)src;
  for(size_t i=0;i<n;i++)d[i]=s[i];
  return dest;
}
