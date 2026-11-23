/* SPDX-License-Identifier: MIT
 * Import Pi4 native ARM xHCI ring/endpoint logic without Pi4 PCIe assumptions.
 * Dynamic 64-bit RP1 BAR / firmware FDT dma-ranges.
 * Does not reset PCIe or touch USB controller until caller has validated both.
 */
#include <stdint.h>
#include <stddef.h>
#include "frf_xhci_probe.h"
#include "pi5_usb_pi4_platform_v137.h"
static struct FRFXHCIProbeInfo probe;
static volatile uint32_t stage;
volatile uint64_t frf_r55_dma_cpu_base;
volatile uint64_t frf_r55_dma_bus_base;
volatile uint64_t frf_r55_dma_window_size;
static uint32_t cached_caps_valid;
uint32_t pi5_pi4_host_platform_state_v137(void){return stage;}
const volatile struct FRFXHCIProbeInfo *frf_xhci_probe_info(void){return &probe;}
uint32_t frf_xhci_probe_run(void){
  return cached_caps_valid?FRFXHCI_PROBE_OK:FRFXHCI_PROBE_NO_DEVICE_MAP;
}
int pi5_pi4_host_platform_prepare_v137(uint64_t rp1_usb_phys,
   uint64_t dma_cpu,uint64_t dma_bus,uint64_t dma_bytes,
   pi5_mmio_read_v137 read,void *context){
  cached_caps_valid=0u;stage=0u;
  frf_r55_dma_window_size=0u;
  if(!read || (rp1_usb_phys!=PI5_RP1_USB0_CANDIDATE &&
               rp1_usb_phys!=PI5_RP1_USB1_CANDIDATE)) return -1;
  /* No hardcoded identity DMA. dma-ranges MUST come from actual FDT/PCIe.
   * 4KB alignment, >=32MB aperture, translation must not overflow 64 bits.
   * Low ~12MB must be visible to RP1 since the host DMA rings live in LE BSS.
   */
  if((dma_cpu&4095u)||(dma_bus&4095u)||(dma_bytes&4095u) ||
     dma_bytes<UINT64_C(32)*1024u*1024u ||
     dma_bytes>UINT64_C(0x1000000000) ||
     dma_cpu>UINT64_MAX-dma_bytes ||
     dma_bus>UINT64_MAX-dma_bytes ||
     dma_cpu>UINT64_C(0x00c00000) ||
     (dma_cpu+dma_bytes)<UINT64_C(0x01000000))return -2;
  pi5_rp1_xhci_info_v129_t g={0};
  if(pi5_rp1_xhci_probe_readonly_v129(rp1_usb_phys,
                 read,context,&g)!=0)return -3;
  /* Keep the original Pi4 host's 64-bit register, TRB and doorbell logic.
   * Its 32-bit virt_base field was widened for Pi5 in this copy of header.
   */
  if((uint64_t)(uintptr_t)rp1_usb_phys!=rp1_usb_phys)return -4;
  struct FRFXHCIProbeInfo p={0};
  p.state=1u;p.status=FRFXHCI_PROBE_OK;
  p.reg_bytes=PI5_RP1_USB_BLOCK_BYTES;
  p.capbase=(uint32_t)g.cap_length|(g.hciversion<<16u);
  p.hcsparams1=g.maxslots|(g.maxintrs<<8u)|(g.maxports<<24u);
  p.hccparams1=(g.ctxbytes==64u)?4u:0u;
  p.dboff=g.doorbell_offset;p.rtsoff=g.runtime_offset;
  p.portsc1=g.portsc1;p.max_ports=g.maxports;
  p.max_slots=g.maxslots;p.max_intrs=g.maxintrs;
  p.hci_version=g.hciversion;p.access_mode=3u;
  p.virt_base=(uintptr_t)rp1_usb_phys;
  p.phys_base=(uint32_t)rp1_usb_phys;
  probe=p;
  frf_r55_dma_cpu_base=dma_cpu;
  frf_r55_dma_bus_base=dma_bus;
  frf_r55_dma_window_size=dma_bytes;
  __asm__ volatile("":::"memory");
  cached_caps_valid=1u;stage=1u;
  return 0;
}
