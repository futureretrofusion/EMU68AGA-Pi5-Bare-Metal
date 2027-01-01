/* SPDX-License-Identifier: MIT */
#ifndef PI5_USB_NATIVE_CORE1_V137_H
#define PI5_USB_NATIVE_CORE1_V137_H
#include <stdint.h>
#include <stddef.h>
#include "../pi5_usb_ring_v130.h"
typedef struct {
   volatile uint32_t launch_rc,core1_stage,error,pcie_status,mouse_count;
   volatile uint32_t mouse_reports,mouse_accepted,mouse_bad;
   volatile uint64_t dma_cpu,dma_pcie,dma_size;
} pi5_usb_native_state_v137_t;
extern pi5_usb_native_state_v137_t pi5_usb_native_state_v137;
int pi5_usb_native_launch_v137(const void *firmware_dtb);
void pi5_usb_native_core1_main_v137(void);
void pi5_usb_native_core1_entry_v137(void);
#endif
