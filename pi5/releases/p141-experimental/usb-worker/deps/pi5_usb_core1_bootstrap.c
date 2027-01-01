/* SPDX-License-Identifier: MIT
 * CPU1 LE USB worker launcher, independent of BE Emu68 CPU0.
 * PSCI CPU_ON context x0 = copy of original firmware DTB at PA 0x02500000.
 */
#include <stdint.h>
#include "pi5_usb_native_core1_v137.h"
#include "pi5_usb_pi4_dma_fdt_v137.h"
#include "pi5_usb_ring_v130.h"
#define FRF_USB_DTB_COPY_PA UINT64_C(0x02500000)
static volatile pi5_usb_ring_v130_t *const ring=
     (volatile pi5_usb_ring_v130_t*)(uintptr_t)PI5_USB_RING_PA;
static void fail(uint8_t why){
   ring->b[9]=why;ring->b[13]=why;
   __asm__ volatile("dsb sy":::"memory");
}
void frf_usb_core1_entry_main(uint64_t dtb_context){
   pi5_usb_ring_init_v130(ring);
   ring->b[9]=0x11u;
   if(dtb_context!=FRF_USB_DTB_COPY_PA){fail(0xd1u);return;}
   const uint8_t *dtb=(const uint8_t*)(uintptr_t)FRF_USB_DTB_COPY_PA;
   if(dtb[0]!=0xd0u || dtb[1]!=0x0du || dtb[2]!=0xfeu || dtb[3]!=0xedu){
       fail(0xd2u);return;
   }
   uint64_t cpu=0,bus=0,size=0;
   if(pi5_usb_pi4_dma_from_fdt_v137(dtb,&cpu,&bus,&size)){
       fail(0xd3u);return;
   }
   if(!size || (cpu&4095u) || (bus&4095u) ||
      cpu>UINT64_C(0x80000) || size<UINT64_C(0x03000000) ||
      size>UINT64_C(0x1000000000) ||
      cpu>UINT64_MAX-size ||bus>UINT64_MAX-size){
       fail(0xd4u);return;
   }
   pi5_usb_native_state_v137.dma_cpu=cpu;
   pi5_usb_native_state_v137.dma_pcie=bus;
   pi5_usb_native_state_v137.dma_size=size;
   ring->b[9]=0x12u;
   __asm__ volatile("dsb sy":::"memory");
   pi5_usb_native_core1_main_v137();
   fail(0xd5u);
}
