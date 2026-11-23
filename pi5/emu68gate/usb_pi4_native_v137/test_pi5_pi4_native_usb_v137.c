#include "pi5_usb_pi4_platform_v137.h"
#include "pi5_usb_pi4_hid_ingress_v137.h"
#include "frf_xhci_probe.h"
#include <stdio.h>
#include <string.h>
extern volatile uint64_t frf_r55_dma_window_size;
static unsigned pass,fail;
#define CK(x) do{if(x)pass++;else {fail++;printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
struct hci {uint64_t base;uint32_t r[0x500/4];};
static int read_mock(void *ctx,uint64_t addr,uint32_t *result) {
 struct hci*h=(struct hci*)ctx;
 if(!h || addr<h->base || addr-h->base>=sizeof(h->r)||(addr&3u))return -1;
 *result=h->r[(addr-h->base)/4u];return 0;
}
int main(void) {
  struct hci h={0};h.base=PI5_RP1_USB0_CANDIDATE;
  h.r[0]=0x01200040u;
  h.r[1]=(2u<<24)|(8u<<8)|32u;
  h.r[4]=4u;h.r[5]=0x2000u;h.r[6]=0x1000u;
  h.r[(0x40+0x400)/4]=0x201u;
  CK(pi5_pi4_host_platform_prepare_v137(h.base,0u,0u,
                       0x40000000u,read_mock,&h)==0);
  const volatile struct FRFXHCIProbeInfo*p=frf_xhci_probe_info();
  CK(p->virt_base==(uintptr_t)h.base);
  CK((uint64_t)p->virt_base>0xffffffffu);
  CK(p->max_slots==32u && p->max_ports==2u && p->access_mode==3u);
  CK(p->dboff==0x2000u && p->rtsoff==0x1000u);
  CK(frf_xhci_probe_run()==FRFXHCI_PROBE_OK);
  CK(frf_r55_dma_window_size==0x40000000u);
  CK(pi5_pi4_host_platform_prepare_v137(h.base,0u,0u,
                  0u,read_mock,&h)<0);
  CK(frf_xhci_probe_run()!=FRFXHCI_PROBE_OK);
  CK(pi5_pi4_host_platform_prepare_v137(h.base,0u,0u,
                  0x40000000u,read_mock,&h)==0);
  CK(pi5_pi4_host_platform_prepare_v137(h.base+4096u,0u,0u,
                  0x40000000u,read_mock,&h)<0);
  CK(pi5_pi4_host_platform_prepare_v137(h.base,0u,0u,
                  0x40000000u,read_mock,&h)==0);
  pi5_usb_ring_v130_t ring={0};
  pi5_usb_ring_init_v130(&ring);
  pi5_pi4_hid_stats_v137_t s={0};
  pi5_usb_mouse_v130_t e={0};
  const uint8_t raw[]={1u,0xfdu,4u};
  CK(pi5_pi4_mouse_submit_v137(&ring,raw,sizeof(raw),0u,0u,&s)==1);
  CK(pi5_usb_ring_take_v130(&ring,&e)==1);
  CK(e.buttons==1 && e.dx==-3 && e.dy==4 && e.wheel==0);
  const uint8_t idreport[]={5u,2u,7u,0xfeu,3u};
  CK(pi5_pi4_mouse_submit_v137(&ring,idreport,sizeof(idreport),
                                 5u,1u,&s)==1);
  CK(pi5_usb_ring_take_v130(&ring,&e)==1);
  CK(e.buttons==2u && e.dx==7 && e.dy==-2 && e.wheel==3);
  const uint8_t other[]={6u,2u,1u,3u,4u};
  CK(pi5_pi4_mouse_submit_v137(&ring,other,sizeof(other),5u,1u,&s)==0);
  CK(s.rejected_id==1u);
  CK(pi5_usb_ring_take_v130(&ring,&e)==0);
  const uint8_t valid_boot[]={3u,0u,0u};
  CK(pi5_pi4_mouse_submit_v137(&ring,valid_boot,3,5,1,&s)==1);
  CK(pi5_usb_ring_take_v130(&ring,&e)==1);
  CK(e.buttons==3u && e.dx==0 && e.dy==0);
  const uint8_t malformed[]={0x81u,9u,2u};
  CK(pi5_pi4_mouse_submit_v137(&ring,malformed,3,5,0,&s)<0);
  CK(s.bad==1u && s.accepted==3u && s.reports==5u);
  printf("Pi4 native xHCI -> Pi5 RP1 DMA/address/HID mouse ingress: %u PASS / %u FAIL\n",pass,fail);
  return fail?1:0;
}
