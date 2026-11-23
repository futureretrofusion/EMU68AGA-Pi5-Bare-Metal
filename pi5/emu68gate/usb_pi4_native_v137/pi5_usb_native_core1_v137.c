/* SPDX-License-Identifier: MIT
 * Pi5 native RP1 USB host standalone on ARM core1, linked into ORIGINAL
 * v1.29 working Emu68 BE JIT boot image, NOT Circle.
 * Hardware initialization cannot block the original Workbench boot.
 * No unverified PCIe reset or DMA identity assumption allowed.
 */
#include <stdint.h>
#include <stddef.h>
#include "pi5_usb_native_core1_v137.h"
#include "pi5_usb_pi4_dma_fdt_v137.h"
#include "pi5_usb_pi4_platform_v137.h"
#include "pi5_usb_pi4_hid_ingress_v137.h"
#include "frf_xhci_host.h"
#include "frf_xhci_probe.h"
#include "pi5_usb_rp1_controller_v137.h"
/* Only native original cores, shared between LE core1 and BE core0. */
pi5_usb_native_state_v137_t pi5_usb_native_state_v137;
static volatile pi5_usb_ring_v130_t *const ring=
         (volatile pi5_usb_ring_v130_t *)(uintptr_t)PI5_USB_RING_PA;
static uint8_t mouse_report[64] __attribute__((aligned(64)));
extern uint8_t pi5_usb_native_stack_end_v137[];
#define PCIe_RP1_ROOT UINT64_C(0x1000120000)
#define PCIe_RP1_STATUS (PCIe_RP1_ROOT+UINT64_C(0x4068))
#define RP1_ONBOARD_USB0 UINT64_C(0x1f00200000)
#define RP1_ONBOARD_USB1 UINT64_C(0x1f00300000)
static inline uint32_t rd32(uint64_t addr){
  uint32_t v=*(volatile uint32_t*)(uintptr_t)addr;
  __asm__ volatile("dsb sy":::"memory");
  return v;
}
static int pci_read(void *ctx,uint64_t address,uint32_t *value){
  (void)ctx;
  if(!value || (address&3u) ||
      !((address>=RP1_ONBOARD_USB0 &&
          address<RP1_ONBOARD_USB0+UINT64_C(0x100000)) ||
        (address>=RP1_ONBOARD_USB1 &&
          address<RP1_ONBOARD_USB1+UINT64_C(0x100000))))return -1;
  *value=rd32(address);
  return 0;
}
static uint32_t pcie_live(void){
   /* This register belongs to the BCM2712 onboard PCIe root complex,
      not the uninitialized RP1 BAR. Do not touch xHCI if link is down. */
   uint32_t st=rd32(PCIe_RP1_STATUS);
   pi5_usb_native_state_v137.pcie_status=st;
   return (st&0x30u)==0x30u;
}
static int valid_ring(void){
 return pi5_usb_ring_ready_v130(ring);
}
void pi5_usb_native_core1_main_v137(void) {
   pi5_usb_native_state_v137.core1_stage=1u;ring->b[9]=0x20u;ring->b[12]=1u;
   /* LE worker must run in EL1 physically identity addressed; original
    * CPU0 BE MMU is core-local and NEVER modified by USB worker. */
   uint64_t currentel=0,sctlr=0;
   __asm__ volatile("mrs %0,CurrentEL":"=r"(currentel));
   if(currentel!=4u){pi5_usb_native_state_v137.error=0xe1u;ring->b[9]=0xe1u;ring->b[13]=0xe1u;return;}
   __asm__ volatile("mrs %0,sctlr_el1":"=r"(sctlr));
   if(sctlr&1u){pi5_usb_native_state_v137.error=0xe2u;ring->b[9]=0xe2u;ring->b[13]=0xe2u;return;}
   if(!valid_ring()){pi5_usb_native_state_v137.error=0xe3u;ring->b[9]=0xe3u;ring->b[13]=0xe3u;return;}
   pi5_usb_native_state_v137.core1_stage=2u;ring->b[9]=0x21u;ring->b[12]=2u;
   if(!pcie_live()){
      pi5_usb_native_state_v137.error=0xe4u;ring->b[9]=0xe4u;ring->b[13]=0xe4u;
      return; /* no PCIe reset, original Workbench continues */
   }
   uint64_t usbbase=0;
   unsigned usbindex=0,rootport=0;
   int connected=pi5_usb_rp1_pick_v137(pci_read,0,
                   &usbbase,&usbindex,&rootport);
   if(connected<0){
      pi5_usb_native_state_v137.error=0xeau;
      ring->b[9]=0xeau;ring->b[13]=0xeau;return;
   }
   ring->b[15]=(uint8_t)usbindex;
   ring->b[16]=(uint8_t)rootport;
   const uint64_t cpu=pi5_usb_native_state_v137.dma_cpu;
   const uint64_t bus=pi5_usb_native_state_v137.dma_pcie;
   const uint64_t size=pi5_usb_native_state_v137.dma_size;
   if(pi5_pi4_host_platform_prepare_v137(usbbase,
                   cpu,bus,size,pci_read,0)){
      pi5_usb_native_state_v137.error=0xe5u;ring->b[9]=0xe5u;ring->b[13]=0xe5u;return;
   }
   pi5_usb_native_state_v137.core1_stage=3u;ring->b[9]=0x22u;ring->b[12]=3u;
   if(!frf_xhci_host_hid_scan_cpu1()){
      pi5_usb_native_state_v137.error=0xe6u;ring->b[9]=0xe6u;ring->b[13]=0xe6u;return;
   }
   const uint32_t count=frf_xhci_host_native_count();
   if(count>8u){pi5_usb_native_state_v137.error=0xe7u;ring->b[9]=0xe7u;ring->b[13]=0xe7u;return;}
   uint32_t mice=0;
   for(uint32_t i=0;i<count;i++){
       uint32_t proto=255u;
       if(frf_xhci_host_native_info(i,&proto,0)&&proto==2u)mice++;
   }
   pi5_usb_native_state_v137.mouse_count=mice;ring->b[14]=(uint8_t)mice;
   pi5_usb_native_state_v137.core1_stage=4u;ring->b[9]=0x23u;ring->b[12]=4u;
   if(!mice){pi5_usb_native_state_v137.error=0xe8u;ring->b[9]=0xe8u;ring->b[13]=0xe8u;return;}
   ring->b[9]=3u; /* physical HID mouse enumerated */
   pi5_pi4_hid_stats_v137_t stats={0};
   for(;;){
      uint32_t got=0,device=0,proto=0;
      if(frf_xhci_host_native_poll_any(mouse_report,sizeof(mouse_report),
                                      &got,&device,&proto) &&
         device<count && proto==2u) {
        (void)pi5_pi4_mouse_submit_v137(ring,mouse_report,got,
                                       0u,0u,&stats);
        pi5_usb_native_state_v137.mouse_reports=stats.reports;
        pi5_usb_native_state_v137.mouse_accepted=stats.accepted;
        pi5_usb_native_state_v137.mouse_bad=stats.bad;
      }
      __asm__ volatile("yield");
   }
}
/* LE boot starts native BE JIT independently of USB success. PSCI is
 * **nonblocking**; NO spin-wait for RP1 initialization and no reset of
 * functioning guest hardware.
 */
int pi5_usb_native_launch_v137(const void *dtb) {
  pi5_usb_native_state_v137.launch_rc=0;
  pi5_usb_native_state_v137.core1_stage=0;
  pi5_usb_native_state_v137.error=0;
  pi5_usb_ring_init_v130(ring);
  ring->b[9]=0x10u; /* LE CPU0 saw native launch request */
  uint64_t cpu=0,bus=0,size=0;
  if(pi5_usb_pi4_dma_from_fdt_v137(dtb,&cpu,&bus,&size)){
      pi5_usb_native_state_v137.error=0x70u;ring->b[9]=0x70u;ring->b[13]=0x70u;return -1;
  }
  /* Pi5 original 0x80000..0xBFFFFF native Emu image sits inside CPU DMA
   * aperture, but unvalidated 64-bit ranges are NEVER programmed into RP1.
   */
  if(!size || (cpu &4095u) || (bus&4095u) ||
     cpu>UINT64_C(0x80000) ||
     size<UINT64_C(32)*1024u*1024u ||
     size>UINT64_C(0x1000000000) ||
     cpu>UINT64_MAX-size ||bus>UINT64_MAX-size){
      pi5_usb_native_state_v137.error=0x71u;ring->b[9]=0x71u;ring->b[13]=0x71u;return -2;
  }
  pi5_usb_native_state_v137.dma_cpu=cpu;
  pi5_usb_native_state_v137.dma_pcie=bus;
  pi5_usb_native_state_v137.dma_size=size;
  ring->b[9]=0x11u; /* FDT DMA validated; PSCI next */
  __asm__ volatile("dsb sy":::"memory");
  /* PSCI SMC CPU_ON target affinity Aff1=1 (0x100), as Pi5 Circle did.
   * Entry is *our small independent LE worker*, not a whole second Circle
   * OS that replaces the original native Amiga JIT.
   */
  register uint64_t x0 __asm__("x0")=UINT64_C(0xC4000003);
  register uint64_t x1 __asm__("x1")=UINT64_C(0x100);
  register uint64_t x2 __asm__("x2")=(uint64_t)(uintptr_t)
                              &pi5_usb_native_core1_entry_v137;
  register uint64_t x3 __asm__("x3")=0;
  __asm__ volatile("smc #0":"+r"(x0):"r"(x1),"r"(x2),"r"(x3)
                  :"x4","x5","x6","x7","x8","x9","x10","x11",
                   "x12","x13","x14","x15","x16","x17","memory");
  pi5_usb_native_state_v137.launch_rc=(uint32_t)x0;
  if((int32_t)x0!=0) {
     ring->b[9]=0xe9u;ring->b[13]=0xe9u;
  } else {
     ring->b[9]=0x12u; /* CORE1 PSCI accepted, USB worker starts */
  }
  return (int)(int32_t)x0;
}
