#include "/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate/pi5_kbd_v203.h"
#include "/home/fff2025/Downloads/EMU68AGA_PI5_P104_AGASTORM_OSD_SCANLINES_GAMEPAD_20261216/pi5_host_hotkeys_p104.h"
#include "/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate/pi5_hid_pad_p89.h"
/* SPDX-License-Identifier: MIT
 * Pi5 native RP1 USB host standalone on ARM core1, linked into ORIGINAL
 * v1.29 working Emu68 BE JIT boot image, NOT Circle.
 * Hardware initialization cannot block the original Workbench boot.
 * No unverified PCIe reset or DMA identity assumption allowed.
 */
#include <stdint.h>
#include <stddef.h>
#include "pi5_usb_native_core1_v137.h"
#include "pi5_rp1_pcie_v146.h"
#include "pi5_fan_v168.h"
#include "pi5_thermal_v169.h"
#include "pi5_fan_v171.h"
#include "pi5_clock_v171.h"
#include "pi5_hid_mouse_v150.h"
#include "pi5_usb_pi4_dma_fdt_v137.h"
#include "pi5_usb_pi4_platform_v137.h"
#include "pi5_usb_pi4_hid_ingress_v137.h"
#include "frf_xhci_host.h"
#include "frf_xhci_probe.h"
#include "pi5_usb_rp1_controller_v137.h"
#include "/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/boot/uart.h"
/* v142 GPIO UART0: live hardware evidence; fixed-field log packets.
 * Only CPU1 prints USB snapshots. No disk writes or Amiga-side code.
 */
extern volatile uint32_t frf_usb_host_phase;
extern volatile uint32_t frf_usb_root_port_max;
extern volatile uint32_t frf_usb_root_port_selected;
extern volatile uint32_t frf_usb_root_port_status;
extern volatile uint32_t frf_usb_port_status_first8[8];
extern volatile uint32_t frf_sdlog_xhci_stage,frf_sdlog_xhci_error;
static void usb_uart_v142(const char *key,uint64_t n) {
    (void)key;
    (void)n;
}
static void usb_scan_snapshot_v142(unsigned index) {
    volatile uint8_t *p=(volatile uint8_t *)(uintptr_t)(0x02600900u+index*32u);
    const volatile struct FRFXHCIHostInfo *h=frf_xhci_host_info();
    uint32_t words[8]={frf_usb_port_status_first8[0],frf_usb_port_status_first8[1],
        frf_usb_port_status_first8[2],frf_usb_root_port_selected,
        frf_usb_root_port_status,frf_usb_host_phase,h?h->error:0xffffffffu,
        frf_xhci_host_native_count()};
    for(unsigned n=0;n<8;n++)for(unsigned j=0;j<4;j++)
        p[n*4u+j]=(uint8_t)(words[n]>>(24u-j*8u));
    __asm__ volatile("dsb sy":::"memory");
}

/* Secondary root must not reset primary controller's shared FAT/boot
 * state or mark its unrelated backend failed. USB HID transport and its
 * private xHCI DMA remain fully active in the second instance. */
void frf2_native_usb_pad_release(void) {}
void frf2_services_usb_backend_state(uint32_t state){(void)state;}
void frf2_usb_boot_clear(void) {}
int frf2_usb_boot_cpu1_scan(void){return 0;}
int frf2_usb_boot_cpu1_load(uint32_t i,void *data,uint32_t size){
 (void)i;(void)data;(void)size;return 0;
}

/* Only native original cores, shared between LE core1 and BE core0. */
pi5_usb_native_state_v137_t pi5_usb_native_state_v137;
static volatile pi5_usb_ring_v130_t *const ring=
         (volatile pi5_usb_ring_v130_t *)(uintptr_t)PI5_USB_RING_PA;
static uint8_t mouse_report[64] __attribute__((aligned(64)));
/* Four real HID endpoints in the donor driver. Map only recognized
 * Mouse application report descriptors; never guess report protocol. */
/* P57: one independent xHCI instance per RP1 controller. The two
 * instances have distinct static DMA rings/DCBAA/event state because
 * the P48 host object is linked twice with its 225 global symbols
 * namespaced for the secondary controller. No controller reset after
 * enumeration of the other controller. Only LE CPU1 accesses both. */
extern int pi5_hid_descriptor_v150(uint32_t,uint32_t,uint32_t,const uint8_t**,uint32_t*);
static hm_desc mouse_maps_v150[2][8];
static uint8_t mouse_kind_v150[2][8];
/* P89 independent pad maps. Gamepad first, mouse unchanged. One Amiga
 * joystick port-1 owner; never convert an arbitrary HID to mouse. */
static p89_desc pad_maps_p89[2][8];
static p89_pad_state pad_states_p89[2][8];
static uint8_t pad_kind_p89[2][8];
static unsigned pad_owner_host_p89=255u,pad_owner_dev_p89=255u;

static unsigned p57_primary_controller;
extern int frf_xhci_host_quiesce_cpu1_v141(void);
extern int frf2_frf_xhci_host_hid_scan_cpu1(void);
extern int frf2_frf_xhci_host_quiesce_cpu1_v141(void);
extern uint32_t frf2_frf_xhci_host_native_count(void);
extern const volatile struct FRFXHCIHostInfo *frf2_frf_xhci_host_info(void);
extern int frf2_frf_xhci_host_native_info(uint32_t,uint32_t*,uint32_t*);
extern int frf2_frf_xhci_host_native_identity(uint32_t,uint32_t*,uint32_t*,uint32_t*);
extern int frf2_frf_xhci_host_native_control(uint32_t,uint8_t,uint8_t,uint16_t,uint16_t,
                                               void*,uint16_t,int,uint32_t*);
extern int frf2_frf_xhci_host_native_poll_any(void*,uint32_t,
                                               uint32_t*,uint32_t*,uint32_t*);
extern int frf2_pi5_hid_descriptor_v150(uint32_t,uint32_t,uint32_t,const uint8_t**,uint32_t*);
static int p57_is_secondary(unsigned controller) {
    return controller!=p57_primary_controller;
}
static int p57_host_scan(unsigned c) {
    return p57_is_secondary(c)?frf2_frf_xhci_host_hid_scan_cpu1():
           frf_xhci_host_hid_scan_cpu1();
}
static int p57_host_quiesce(unsigned c) {
    return p57_is_secondary(c)?frf2_frf_xhci_host_quiesce_cpu1_v141():
           frf_xhci_host_quiesce_cpu1_v141();
}
static uint32_t p57_host_count(unsigned c) {
    return p57_is_secondary(c)?frf2_frf_xhci_host_native_count():
           frf_xhci_host_native_count();
}
static const volatile struct FRFXHCIHostInfo *p57_host_info(unsigned c) {
    return p57_is_secondary(c)?frf2_frf_xhci_host_info():frf_xhci_host_info();
}
static int p57_host_native_info(unsigned c,uint32_t i,uint32_t *proto,uint32_t *iface) {
    return p57_is_secondary(c)?frf2_frf_xhci_host_native_info(i,proto,iface):
           frf_xhci_host_native_info(i,proto,iface);
}
static int p57_host_identity(unsigned c,uint32_t i,uint32_t *vid,uint32_t *pid,uint32_t *len) {
    return p57_is_secondary(c)?frf2_frf_xhci_host_native_identity(i,vid,pid,len):
           frf_xhci_host_native_identity(i,vid,pid,len);
}
static int p57_host_control(unsigned c,uint32_t i,uint8_t rt,uint8_t req,
                   uint16_t value,uint16_t iface,void *data,uint16_t len,int dir,uint32_t *got) {
    return p57_is_secondary(c)?
        frf2_frf_xhci_host_native_control(i,rt,req,value,iface,data,len,dir,got):
        frf_xhci_host_native_control(i,rt,req,value,iface,data,len,dir,got);
}
static int p57_host_descriptor(unsigned c,uint32_t i,uint32_t iface,uint32_t len,
                     const uint8_t **desc,uint32_t *actual) {
    return p57_is_secondary(c)?
           frf2_pi5_hid_descriptor_v150(i,iface,len,desc,actual):
           pi5_hid_descriptor_v150(i,iface,len,desc,actual);
}
static int p57_host_poll(unsigned c,void *dst,uint32_t capacity,uint32_t *got,
                        uint32_t *device,uint32_t *proto) {
    return p57_is_secondary(c)?
           frf2_frf_xhci_host_native_poll_any(dst,capacity,got,device,proto):
           frf_xhci_host_native_poll_any(dst,capacity,got,device,proto);
}
extern int pi5_hid_descriptor_v150(uint32_t,uint32_t,uint32_t,const uint8_t**,uint32_t*);
static void hid_diag_v150(unsigned i,unsigned off,uint32_t v){
    (void)i;(void)off;(void)v;
}
static int hid_clip_v150(int x){return x>127?127:x<-128?-128:x;}

/* Independent, cross-endian status bytes: HST=stage, 13=error,
 * 17=heartbeat, 20=xHCI host error, 21=xHCI phase.
 * Only the LE core1 worker writes running stage/heartbeat.
 */
extern volatile uint32_t frf_usb_host_phase;
extern int frf_xhci_host_quiesce_cpu1_v141(void);
static uint64_t last_diag_tick_v139;
static uint32_t rd32(uint64_t);
static void rp1_wr32_v146(uint64_t,uint32_t);
static unsigned fan_ok_v170,fan_pct_v170=100,fan_pwm_active_v170,fan_failed_v170;
static uint64_t fan_temp_tick_v170;
static void fan_apply_v170(unsigned pct){
 if(!fan_ok_v170)return;
 if(fan_failed_v170)pct=100;
 if(pct==fan_pct_v170 && (fan_pwm_active_v170 || pct==100))return;
 int rc=pct<100?fan_pwm_v171(rd32,rp1_wr32_v146,pct):0;
 if(pct<100 && rc==1){
    fan_pct_v170=pct;fan_pwm_active_v170=1;
 }else{
    if(pct<100)fan_failed_v170=(unsigned)-rc;
    ring->b[0x844u]=(uint8_t)pi5_fan_on_v168(rd32,rp1_wr32_v146);
    fan_pct_v170=100;fan_pwm_active_v170=0;
 }
 ring->b[0x845u]=(uint8_t)fan_pct_v170;
 ring->b[0x846u]=(uint8_t)fan_failed_v170;
 __asm__ volatile("dsb sy":::"memory");
}
static unsigned thermal_enabled_v169,thermal_pending_v169,thermal_dead_v169,thermal_index_v169;
static uint64_t thermal_poll_v169,thermal_next_v169,thermal_sent_v169;
static volatile uint32_t thermal_msg_v169[16] __attribute__((aligned(64)));
static uint32_t thermal_values_v169[4],thermal_valid_v169;
static uint8_t thermal_seq_v169;
static unsigned clock_attempt_v171;
static void fan_reg_diag_v171(void){
 if(!fan_ok_v170)return;
 uint32_t vals[4]={rd32(F170_CLK),rd32(F170_CLK+4),rd32(F170_PWM),rd32(F170_PWM+0x44)};
 for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)
     ring->b[0xb20+i*4+j]=(uint8_t)(vals[i]>>(24-8*j));
 __asm__ volatile("dmb sy":::"memory");
}
static void thermal_publish_v169(void){
    ring->b[0xb00]=++thermal_seq_v169;
    __asm__ volatile("dmb sy":::"memory");
    for(unsigned i=0;i<4;i++)
        for(unsigned j=0;j<4;j++)ring->b[0xb04+4*i+j]=(uint8_t)(thermal_values_v169[i]>>(24-8*j));
    ring->b[0xb01]=(uint8_t)thermal_valid_v169;
    ring->b[0xb02]=(uint8_t)thermal_dead_v169;
    __asm__ volatile("dmb sy":::"memory");
    ring->b[0xb00]=++thermal_seq_v169;
}
void pi5_usb_diag_pulse_v139(void) {
    if(!thermal_enabled_v169)return;
    uint64_t now,hz;
    __asm__ volatile("mrs %0,cntvct_el0":"=r"(now));
    if(now<thermal_poll_v169)return;
    __asm__ volatile("mrs %0,cntfrq_el0":"=r"(hz));
    if(!hz)return;
    thermal_poll_v169=now+hz/100;
    if(thermal_dead_v169 || (fan_temp_tick_v170 && now-fan_temp_tick_v170>3*hz)){
        fan_apply_v170(100);
        if(thermal_dead_v169)return;
    }
    const uintptr_t p=(uintptr_t)thermal_msg_v169;
    if((p&63u)||p>=0x40000000u){thermal_dead_v169=2;thermal_publish_v169();return;}
    const uint32_t req=(uint32_t)p|8u;
    volatile uint32_t *const m=(volatile uint32_t*)(uintptr_t)0x107c013880ull;
    if(thermal_pending_v169){
        if(!(m[0x18/4]&0x40000000u)){
            const uint32_t reply=m[0];
            if(reply==req){
                __asm__ volatile("dsb sy\ndc ivac,%0\ndsb sy"::"r"(p):"memory");
                uint32_t v=0;unsigned i=thermal_index_v169;
                if(i==4){
                    ring->b[0x847u]=(uint8_t)(clock_decode_v171(thermal_msg_v169)?2:3);
                    thermal_index_v169=0;thermal_pending_v169=0;
                    thermal_next_v169=now+hz/4;thermal_publish_v169();
                    return;
                }
                if(thermal_decode_v169(thermal_msg_v169,i,&v)){
                    thermal_values_v169[i]=v;thermal_valid_v169|=1u<<i;
                    if(i==0){
                        fan_temp_tick_v170=now;
                        fan_apply_v170(fan_target_v170(v,fan_pct_v170));
                        fan_reg_diag_v171();
                    }
                }else{
                    thermal_valid_v169&=~(1u<<i);
                    if(i==0)fan_apply_v170(100);
                }
                thermal_index_v169=(i+1)%4;thermal_pending_v169=0;
                /* Wait for a complete fresh set of readings, then one
                   request only. No recurring attempts to defeat limits. */
                if(i==3 && !clock_attempt_v171 &&
                   clock_can_request_v171(thermal_valid_v169,thermal_values_v169)){
                    clock_attempt_v171=1;thermal_index_v169=4;
                    ring->b[0x847u]=1;
                }
                thermal_next_v169=now+hz/4;thermal_publish_v169();
                return;
            }
        }
        if(now-thermal_sent_v169>hz){
            if(thermal_index_v169==4)ring->b[0x847u]=4;
            thermal_dead_v169=1;thermal_valid_v169=0;thermal_publish_v169();
        }
        return;
    }
    if(now<thermal_next_v169 || (m[0x38/4]&0x80000000u))return;
    if(thermal_index_v169==4)clock_build_v171(thermal_msg_v169);
    else thermal_build_v169(thermal_msg_v169,thermal_index_v169);
    __asm__ volatile("dsb sy\ndc cvac,%0\ndsb sy"::"r"(p):"memory");
    m[0x20/4]=req;
    __asm__ volatile("dsb sy":::"memory");
    thermal_sent_v169=now;thermal_pending_v169=1;
}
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
/* Linux kernel_2712.img (System_2712.map, 2026-11-23) calls
 * dwc3_phy_setup / dwc3_core_init / dwc3_set_mode / dwc3_host_init
 * BEFORE xhci_plat_probe. The original v137 Pi4 donor only touched
 * xHCI registers. RP1 USB is DWC3-host + xHCI, not just bare xHCI.
 *
 * This is a conservative, *non-resetting* subset of Linux DWC3 setup:
 * validate Synopsys signature and RP1 BAR, preserve unrelated bits,
 * avoid touching PCIe bridge and any core0/BE state.
 * See rpi-6.18.y drivers/usb/dwc3/{core.c,core.h,host.c}.
 */
#define PI5_DWC3_GSBUSCFG1    UINT64_C(0xc104)
#define PI5_DWC3_GCTL         UINT64_C(0xc110)
#define PI5_DWC3_GUCTL1       UINT64_C(0xc11c)
#define PI5_DWC3_GSNPSID      UINT64_C(0xc120)
#define PI5_DWC3_GUSB2PHYCFG  UINT64_C(0xc200)
#define PI5_DWC3_GUSB3PIPECTL UINT64_C(0xc2c0)
static inline void pi5_dwc3_wr32_v140(uint64_t addr,uint32_t v) {
  *(volatile uint32_t *)(uintptr_t)addr=v;
  __asm__ volatile("dsb sy":::"memory");
}
static int pi5_dwc3_prepare_v140(uint64_t base) {
  if(base!=RP1_ONBOARD_USB0 && base!=RP1_ONBOARD_USB1)return -1;
  const uint32_t id=rd32(base+PI5_DWC3_GSNPSID);
  const uint32_t family=id&UINT32_C(0xffff0000);
  /* DWC3 "U3" and DWC31/32 signatures. No writes on unknown IP. */
  if(family!=UINT32_C(0x55330000) &&
     family!=UINT32_C(0x33310000) &&
     family!=UINT32_C(0x33320000))return -2;
  const uint32_t gctl=rd32(base+PI5_DWC3_GCTL);
  const uint32_t hs=rd32(base+PI5_DWC3_GUSB2PHYCFG);
  const uint32_t ss=rd32(base+PI5_DWC3_GUSB3PIPECTL);
  const uint32_t ctl=rd32(base+PI5_DWC3_GUCTL1);
  const uint32_t bus=rd32(base+PI5_DWC3_GSBUSCFG1);
  if((gctl|hs|ss|ctl|bus)==UINT32_C(0xffffffff) ||
     gctl==UINT32_C(0xffffffff) || hs==UINT32_C(0xffffffff) ||
     ss==UINT32_C(0xffffffff) || ctl==UINT32_C(0xffffffff) ||
     bus==UINT32_C(0xffffffff))return -3;
  /* Linux rp1.dtsi: dr_mode="host", snps,axi-pipe-limit=<8>,
   * parkmode-disable-{ss,hs,fsls}, dis_rxdet_inp3_quirk. */
  const uint32_t hs_new=hs & ~(UINT32_C(1)<<6);
  const uint32_t ss_new=(ss & ~(UINT32_C(1)<<17)) |
                          (UINT32_C(1)<<28);
  const uint32_t ctl_new=ctl | (UINT32_C(7)<<15) |
                          (UINT32_C(1)<<19);
  const uint32_t bus_new=(bus & ~(UINT32_C(15)<<8)) |
                          (UINT32_C(7)<<8);
  const uint32_t gctl_new=(gctl & ~(UINT32_C(3)<<12)) |
                           (UINT32_C(1)<<12);
  if(hs_new!=hs)pi5_dwc3_wr32_v140(base+PI5_DWC3_GUSB2PHYCFG,hs_new);
  if(ss_new!=ss)pi5_dwc3_wr32_v140(base+PI5_DWC3_GUSB3PIPECTL,ss_new);
  if(ctl_new!=ctl)pi5_dwc3_wr32_v140(base+PI5_DWC3_GUCTL1,ctl_new);
  if(bus_new!=bus)pi5_dwc3_wr32_v140(base+PI5_DWC3_GSBUSCFG1,bus_new);
  if(gctl_new!=gctl)pi5_dwc3_wr32_v140(base+PI5_DWC3_GCTL,gctl_new);
  return ((rd32(base+PI5_DWC3_GCTL)&(UINT32_C(3)<<12))==
            (UINT32_C(1)<<12)) ? 0 : -4;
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
/* v145: read-only evidence of actual RP1 PCIe/BAR/controller state.
 * Dedicated bytes 0x800..0x83f lie beyond the 128*8-byte SPSC FIFO.
 * Store endian-stable bytes; do not affect USB controller initialization.
 */
static void pi5_usb_hw_diag_v145(unsigned off,uint32_t value) {
    if (off>0x3cu || (off&3u))return;
    for(unsigned i=0;i<8u;i++)
        ring->b[0x800u+off+i]=(uint8_t)(value>>(24u-8u*i));
    __asm__ volatile("dmb ish":::"memory");
}

static void rp1_wr32_v146(uint64_t a,uint32_t v) {
 *(volatile uint32_t*)(uintptr_t)a=v;
 __asm__ volatile("dsb sy":::"memory");
}
static void rp1_wr16_v146(uint64_t a,uint16_t v) {
 *(volatile uint16_t*)(uintptr_t)a=v;
 __asm__ volatile("dsb sy":::"memory");
}
void pi5_usb_native_core1_main_v137(void) {
   pi5_usb_native_state_v137.core1_stage=1u;ring->b[9]=0x20u;ring->b[12]=1u;pi5_usb_diag_pulse_v139();
   usb_uart_v142("CORE1_STARTED",1u);
   /* LE worker must run in EL1 physically identity addressed; original
    * CPU0 BE MMU is core-local and NEVER modified by USB worker. */
   uint64_t currentel=0,sctlr=0;
   __asm__ volatile("mrs %0,CurrentEL":"=r"(currentel));
   if(currentel!=4u){pi5_usb_native_state_v137.error=0xe1u;ring->b[9]=0xe1u;ring->b[13]=0xe1u;return;}
   __asm__ volatile("mrs %0,sctlr_el1":"=r"(sctlr));
   if(sctlr&1u){pi5_usb_native_state_v137.error=0xe2u;ring->b[9]=0xe2u;ring->b[13]=0xe2u;return;}
   if(!valid_ring()){pi5_usb_native_state_v137.error=0xe3u;ring->b[9]=0xe3u;ring->b[13]=0xe3u;return;}
   pi5_usb_native_state_v137.core1_stage=2u;ring->b[9]=0x21u;ring->b[12]=2u;pi5_usb_diag_pulse_v139();
   usb_uart_v142("RP1_PCIE_STATUS",rd32(PCIe_RP1_STATUS));
   pi5_usb_hw_diag_v145(0u,rd32(PCIe_RP1_STATUS));
   if(!pcie_live()){
      pi5_usb_native_state_v137.error=0xe4u;ring->b[9]=0xe4u;ring->b[13]=0xe4u;
      return; /* no PCIe reset, original Workbench continues */
   }
   /* Repair only when actual DWC3 identification is absent. */
   if(!r146_dwc(rd32(RP1_ONBOARD_USB0+PI5_DWC3_GSNPSID)) &&
      !r146_dwc(rd32(RP1_ONBOARD_USB1+PI5_DWC3_GSNPSID))) {
       ring->b[9]=0x40u;
       int pr=r146_init(rd32,rp1_wr32_v146,rp1_wr16_v146,pi5_usb_hw_diag_v145,
          pi5_usb_native_state_v137.dma_cpu,
          pi5_usb_native_state_v137.dma_pcie,
          pi5_usb_native_state_v137.dma_size);
       pi5_usb_hw_diag_v145(60u,(uint32_t)pr);
       ring->b[0x840u]=0xa5u;
       if(pr){ring->b[9]=0xebu;ring->b[13]=(uint8_t)-pr;return;}
   }
   /* GPIO45 is the dedicated onboard fan control. Do not issue any
    * GPIO writes unless one real DWC3 signature confirms RP1 access.
    * Keep cooling asserted regardless of USB scan success. */
   ring->b[0x844u]=4u;
   if(r146_dwc(rd32(RP1_ONBOARD_USB0+PI5_DWC3_GSNPSID)) ||
      r146_dwc(rd32(RP1_ONBOARD_USB1+PI5_DWC3_GSNPSID))){
       ring->b[0x844u]=(uint8_t)pi5_fan_on_v168(rd32,rp1_wr32_v146);
   }
   __asm__ volatile("dsb sy":::"memory");
   fan_ok_v170=ring->b[0x844u]==1u;
   ring->b[0x845u]=fan_ok_v170?100u:0u;
   thermal_enabled_v169=1;pi5_usb_diag_pulse_v139();
   /* Each read is from an RP1 aperture already used by v144.
    * Read-only snapshots BEFORE any DWC3 writes; never force PCIe state.
    */
   pi5_usb_hw_diag_v145(4u,rd32(RP1_ONBOARD_USB0+PI5_DWC3_GSNPSID));
   pi5_usb_hw_diag_v145(8u,rd32(RP1_ONBOARD_USB1+PI5_DWC3_GSNPSID));
   pi5_usb_hw_diag_v145(12u,rd32(RP1_ONBOARD_USB0));
   pi5_usb_hw_diag_v145(16u,rd32(RP1_ONBOARD_USB1));
   pi5_usb_hw_diag_v145(20u,rd32(RP1_ONBOARD_USB0+4u));
   pi5_usb_hw_diag_v145(24u,rd32(RP1_ONBOARD_USB1+4u));
   ring->b[0x840u]=0xa5u;
   /* Initialise BOTH RP1 DWC3 wrappers before testing PORTSC.
    * The USB mouse may be connected to either controller, and leaving
    * a PHY suspended masks port-connect detection.
    * Negative results are diagnostic-only, no blind register writes.
    */
   ring->b[9]=0x22u;
   int d0=pi5_dwc3_prepare_v140(RP1_ONBOARD_USB0);
   int d1=pi5_dwc3_prepare_v140(RP1_ONBOARD_USB1);
   usb_uart_v142("DWC3_0_RESULT",(uint32_t)d0);
   usb_uart_v142("DWC3_1_RESULT",(uint32_t)d1);
   usb_uart_v142("DWC3_0_ID",rd32(RP1_ONBOARD_USB0+PI5_DWC3_GSNPSID));
   usb_uart_v142("DWC3_1_ID",rd32(RP1_ONBOARD_USB1+PI5_DWC3_GSNPSID));
   ring->b[18]=(uint8_t)(d0==0 ? 1u:0u);
   ring->b[19]=(uint8_t)(d1==0 ? 1u:0u);
   ring->b[22]=(uint8_t)(d0==0 ? 0u:-d0);
   ring->b[23]=(uint8_t)(d1==0 ? 0u:-d1);
   ring->b[9]=0x23u;
   pi5_usb_diag_pulse_v139();
   /* v141: RP1 hosts differ from Pi4's single VL805 hub: each host has
    * one USB2 + one USB3 companion. The first root CCS read occurs
    * BEFORE xHCI RUN and may not expose a newly attached mouse.
    * Try BOTH independent controllers, with a strict xHCI DMA shutdown
    * before reusing global host ring buffers for a second controller.
    */
   uint64_t preferred_base=0;
   unsigned preferred_index=0,preferred_port=0;
   int connected=pi5_usb_rp1_pick_v137(pci_read,0,
            &preferred_base,&preferred_index,&preferred_port);
   pi5_usb_hw_diag_v145(28u,(uint32_t)connected);
   usb_uart_v142("PICK_RESULT",(uint32_t)connected);
   usb_uart_v142("PICK_INDEX",preferred_index);
   usb_uart_v142("PICK_PORT",preferred_port);
   if(connected<0) {
      pi5_usb_native_state_v137.error=0xeau;
      ring->b[9]=0xeau;ring->b[13]=0xeau;return;
   }
   ring->b[48]=0xffu; /* selected xHCI index if mouse really found */
   ring->b[49]=0u;    /* attempted controller bitmask */
   for(unsigned x=50;x<=55;x++)ring->b[x]=0u;
   const uint64_t candidates[2]={RP1_ONBOARD_USB0,RP1_ONBOARD_USB1};
   const uint64_t cpu=pi5_usb_native_state_v137.dma_cpu;
   const uint64_t bus=pi5_usb_native_state_v137.dma_pcie;
   const uint64_t size=pi5_usb_native_state_v137.dma_size;
   unsigned scanned[2]={0u,0u};
   int any_success=0,mouse_found=0,had_platform_error=0;
   unsigned keyboard203=255u,keyboard_host203=255u;
   unsigned total_mice=0u;
   p57_primary_controller=preferred_index;
   ring->b[0xc07u]=ring->b[0xc08u]=0u; /* active roots / keyboard root */

   /* Until a mouse is found, safely retry both hosts. Only one host
      may own the common DMA buffers at any point. */
   uint32_t rounds=0;
   for(;;) {
   ++rounds;
   for(unsigned j=0;j<4;j++)ring->b[0x940u+j]=(uint8_t)(rounds>>(24u-j*8u));
   any_success=had_platform_error=0;
   for(unsigned attempt=0;attempt<2u;attempt++) {
      const unsigned index=attempt==0 ? preferred_index : 1u-preferred_index;
      const uint64_t usbbase=candidates[index];
      usb_uart_v142("SCAN_HOST",index);
      usb_uart_v142("SCAN_BASE",usbbase);
      if(scanned[index]) {
         /* Only quiesce this controller before reinitialising it on a
          * retry. NEVER halt the other active root or reuse its DMA rings. */
         ring->b[9]=0x26u;
         if(!p57_host_quiesce(index)) {
            ring->b[13]=0xe6u;ring->b[9]=0xe6u;return;
         }
         scanned[index]=0u;
      }
      ring->b[9]=0x24u;ring->b[15]=(uint8_t)index;
      ring->b[16]=attempt==0 ? (uint8_t)preferred_port : 0u;
      ring->b[49]|=(uint8_t)(1u<<index);
      ring->b[9]=0x25u;
      usb_uart_v142("PLATFORM_ENTER",index);
      if(pi5_pi4_host_platform_prepare_v137(usbbase,
             cpu,bus,size,pci_read,0)) {
          usb_uart_v142("PLATFORM_FAILED",index);
          had_platform_error=1;
          ring->b[50u+index]=0xe5u;
          continue;
      }
      pi5_usb_native_state_v137.core1_stage=3u;
      ring->b[9]=0x27u;ring->b[12]=3u;
      pi5_usb_diag_pulse_v139();
      usb_uart_v142("PLATFORM_READY",index);
      scanned[index]=1u;
      usb_uart_v142("XHCI_SCAN_BEGIN",index);
      if(!p57_host_scan(index)) {
          usb_scan_snapshot_v142(index);
          const volatile struct FRFXHCIHostInfo *h=p57_host_info(index);
          ring->b[50u+index]=h?(uint8_t)h->error:0xffu;
          ring->b[20]=ring->b[50u+index];
          ring->b[57u+index]=(uint8_t)frf_usb_host_phase;
          continue;
      }
      usb_uart_v142("XHCI_SCAN_PASS",index);
      usb_scan_snapshot_v142(index);
      any_success=1;
      const uint32_t count=p57_host_count(index);
      ring->b[52u+index]=(uint8_t)(count>255u?255u:count);
      if(count>8u) {
          ring->b[50u+index]=0xe7u;
          continue;
      }
      uint32_t mice=0;
      unsigned found_keyboard_this_root=0u;
      if(count)ring->b[0xc07u]|=(uint8_t)(1u<<index);
      for(unsigned i=0;i<8u;i++){
          mouse_kind_v150[index][i]=0u;
          hm_clear(&mouse_maps_v150[index][i]);
          pad_kind_p89[index][i]=0u;
          p89_clear(&pad_maps_p89[index][i],sizeof(p89_desc));
          p89_clear(&pad_states_p89[index][i],sizeof(p89_pad_state));
      }
      for(uint32_t i=0;i<count && i<8u;i++) {
          uint32_t proto=255u,iface=0u,vid=0u,pid=0u,len=0u,got=0u;
          const uint8_t *desc=0;
          if(!p57_host_native_info(index,i,&proto,&iface))continue;
          if(proto==1u && keyboard_host203==255u){
              keyboard_host203=index;keyboard203=i;
              found_keyboard_this_root=1u;
              ring->b[0xc08u]=(uint8_t)index;
              /* Explicitly request boot protocol and report idle before
               * interrupt TDs are armed. Some composite devices ignore
               * SET_PROTOCOL during configuration but accept it here. */
              ring->b[0xc03u]=(uint8_t)p57_host_control(index,i,0x21u,0x0bu,0u,(uint16_t)iface,0,0u,0,0);
              (void)p57_host_control(index,i,0x21u,0x0au,0x0400u,(uint16_t)iface,0,0u,0,0);
              uint8_t protocol=0xffu;uint32_t actual=0;
              int rc=p57_host_control(index,i,0xa1u,0x03u,0u,(uint16_t)iface,&protocol,1u,1,&actual);
              ring->b[0xc04u]=(uint8_t)(rc&&actual==1u?protocol:0xffu);
          }
          (void)p57_host_identity(index,i,&vid,&pid,&len);
          hid_diag_v150(i,0,(vid<<16)|pid);
          hid_diag_v150(i,1,(proto<<24)|(iface<<16)|(len&65535u));
          const int ugreen=(vid==0x2b89u && pid==0x0043u && iface==1u && proto==2u);
          if(proto!=1u && len && len<=4096u &&
             p57_host_descriptor(index,i,iface,len,&desc,&got) &&
             got==len && p89_parse(&pad_maps_p89[index][i],desc,got)){
              pad_kind_p89[index][i]=1u;
              if(pad_owner_host_p89==255u){
                  pad_owner_host_p89=index;pad_owner_dev_p89=i;
                  ring->b[P89_PAD_DIAG]=(uint8_t)(0x80u | (index<<4u) | i);
                  /* Read-only host diagnostics in unused ring bytes.
                   * Never leak controller serial or wireless details. */
                  ring->b[0xf94u]=(uint8_t)(vid>>8u);
                  ring->b[0xf95u]=(uint8_t)vid;
                  ring->b[0xf96u]=(uint8_t)(pid>>8u);
                  ring->b[0xf97u]=(uint8_t)pid;
                  p89_publish(ring,0u); /* neutral until first real report */
              }
          }
          if(ugreen) {
              /* Actual UGREEN interface 1 descriptor: Report ID 2,
               * 8 buttons, packed signed 12-bit X/Y, vertical wheel,
               * horizontal pan, vendor ID B5. Explicit REPORT protocol,
               * then read/validate the live descriptor; never guess. */
              if(len==105u &&
                 p57_host_descriptor(index,i,iface,len,&desc,&got) &&
                 hm_parse(&mouse_maps_v150[index][i],desc,got) &&
                 p57_host_control(index,i,0x21u,0x0bu,1u,
                        (uint16_t)iface,0,0u,0,0))
                  mouse_kind_v150[index][i]=2u;
          } else if(proto==2u)mouse_kind_v150[index][i]=1u;
          else if(proto==0u && !pad_kind_p89[index][i] &&
               len && len<=4096u &&
               p57_host_descriptor(index,i,iface,len,&desc,&got) &&
               hm_parse(&mouse_maps_v150[index][i],desc,got))
              mouse_kind_v150[index][i]=2u;
          hid_diag_v150(i,2,(got<<16)|mouse_kind_v150[index][i]);
          if(mouse_kind_v150[index][i]){
              ++mice;
              if(mice==1u)ring->b[0x9c0u]=(uint8_t)i;
          }
      }
      ring->b[54u+index]=(uint8_t)mice;
      usb_uart_v142("HID_MOUSE_COUNT",mice);
      total_mice+=mice;
      pi5_usb_native_state_v137.mouse_count=total_mice;
      ring->b[14]=(uint8_t)total_mice;
      ring->b[57u+index]=(uint8_t)frf_usb_host_phase;
      ring->b[9]=0x29u;ring->b[12]=4u;
      pi5_usb_diag_pulse_v139();
      if(mice || found_keyboard_this_root || pad_owner_host_p89==index) {
         if(ring->b[48]==255u)ring->b[48]=(uint8_t)index;
         ring->b[13]=0u;
         mouse_found=1;
         /* Do not break: other RP1 controller may hold the keyboard or
          * mouse. Both host instances preserve their own DMA/slot state. */
      }
      /* Host enumerated but not a physical mouse; try other RP1 host. */
   }
   if(mouse_found)break;
   total_mice=0u;
   const uint8_t err=any_success?0xe8u:(had_platform_error?0xe5u:0xe6u);
   pi5_usb_native_state_v137.error=err;
   ring->b[9]=0x2au;ring->b[13]=err; /* live retry, not terminal E8 */
   uint64_t now,hz,start;
   __asm__ volatile("mrs %0,cntvct_el0":"=r"(start));
   __asm__ volatile("mrs %0,cntfrq_el0":"=r"(hz));
   if(!hz)hz=54000000u;
   do {
       pi5_usb_diag_pulse_v139();
       __asm__ volatile("yield");
       __asm__ volatile("mrs %0,cntvct_el0":"=r"(now));
   } while(now-start<hz*2u);
   }
   pi5_usb_native_state_v137.error=0u;
   ring->b[9]=3u; /* physical HID input enumerated */
   ring->b[KBD_STATUS203]=(keyboard_host203!=255u)?
                 (ring->b[0xc03u]||ring->b[0xc04u]==0u?2u:1u):0u;
   pi5_kbd_state203 keys203={0};
   p90_host_keys_t hotkeys90={0};
   uint8_t retry203[8]={0};
   unsigned retry_pending203=0;
   const uint32_t count_by_host[2]={p57_host_count(0u),p57_host_count(1u)};
   pi5_pi4_hid_stats_v137_t stats={0};
   uint32_t logged_reports=0;
   for(;;){
      pi5_usb_diag_pulse_v139();
      uint32_t got=0,device=0,proto=0;
      if(retry_pending203){
          int kr=pi5_kbd_report203(ring,&keys203,retry203,8u);
          if(kr!=0)retry_pending203=0;
      }
      /* Round-robin: retain both xHC state machines and independent
       * transfer rings, with CPU1 as the sole hardware owner. */
      for(unsigned budget=0u;budget<4u;budget++){
      unsigned completed_this_pass=0u;
      for(unsigned poll_host=0u;poll_host<2u;poll_host++){
      if(!(ring->b[0xc07u]&(uint8_t)(1u<<poll_host)))continue;
      got=device=proto=0u;
      int got_report203=p57_host_poll(poll_host,mouse_report,sizeof(mouse_report),
                                      &got,&device,&proto);
      if(got_report203)++completed_this_pass;
      if(got_report203 && poll_host==keyboard_host203 &&
         device==keyboard203 && proto==1u){
          ring->b[0xc05u]=(uint8_t)got;
          if(ring->b[0xc06u]!=255u)++ring->b[0xc06u];
      }
      if(got_report203 && poll_host==keyboard_host203 &&
         device==keyboard203 && proto==1u && got!=8u){
          /* Invalid keyboard packet cannot complete an armed ARM reset. */
          p90_hotkeys_fault(&hotkeys90);
      }
      if(got_report203 && poll_host==keyboard_host203 &&
         device==keyboard203 && proto==1u && got==8u){
          ring->b[KBD_STATUS203]=3u;
          uint8_t clean81[8];
          /* P90: left-side ARM chord is recognized in every VALID boot
           * report, in any press order, with no artificial 750ms hold.
           * An invalid/rollover report cannot alter guest or host state. */
          if(p90_filter_hotkeys(ring,&hotkeys90,mouse_report,clean81)>0){
              int kr=pi5_kbd_report203(ring,&keys203,clean81,8u);
              if(kr==0){for(unsigned j=0;j<8;j++)retry203[j]=clean81[j];retry_pending203=1;}
              else if(kr>0)retry_pending203=0;
          }
      }
      if(got_report203 && device<count_by_host[poll_host] &&
         device<8u && pad_kind_p89[poll_host][device] &&
         poll_host==pad_owner_host_p89 && device==pad_owner_dev_p89 &&
         proto==0u && got>0u && got<=64u){
          uint8_t pad_sample=0u;
          if(p89_decode(&pad_maps_p89[poll_host][device],
                        &pad_states_p89[poll_host][device],
                        mouse_report,got,&pad_sample)){
              p89_publish(ring,pad_sample);
              ring->b[P89_PAD_REPORTS]++;
              ring->b[0xf99u]++; /* valid pad reports, 8-bit rolling */
          }
      }
      if(got_report203 && device<count_by_host[poll_host] &&
         device<8u && mouse_kind_v150[poll_host][device] &&
         !pad_kind_p89[poll_host][device]) {
        if(logged_reports<12u){
            usb_uart_v142("REPORT_LENGTH",got);
            usb_uart_v142("REPORT_DEVICE",device);
            usb_uart_v142("REPORT_HEAD",
                  ((uint32_t)mouse_report[0]<<24)|
                  ((uint32_t)mouse_report[1]<<16)|
                  ((uint32_t)mouse_report[2]<<8)|
                  (uint32_t)mouse_report[3]);
            logged_reports++;
        }
        int accepted=0;
        if(mouse_kind_v150[poll_host][device]==1u)
            accepted=pi5_pi4_mouse_submit_v137(ring,mouse_report,got,0u,0u,&stats);
        else {
            uint8_t buttons;int dx,dy,wheel;
            if(hm_decode(&mouse_maps_v150[poll_host][device],
                         mouse_report,got,&buttons,&dx,&dy,&wheel)){
                /* SPSC uses signed bytes. Split large genuine deltas, at most
                 * 17 packets per poll to avoid starving the other endpoints. */
                for(unsigned n=0;n<17;n++){
                    int x=hid_clip_v150(dx),y=hid_clip_v150(dy),z=hid_clip_v150(wheel);
                    uint8_t buf[4]={buttons,(uint8_t)x,(uint8_t)y,(uint8_t)z};
                    int rc=pi5_pi4_mouse_submit_v137(ring,buf,4u,0u,0u,&stats);
                    if(rc!=1)break;
                    accepted=1;dx-=x;dy-=y;wheel-=z;
                    if(!dx&&!dy&&!wheel)break;
                }
            }
        }
        hid_diag_v150(device,3,(got<<24)|((uint32_t)mouse_report[0]<<16)|
                   ((uint32_t)mouse_report[1]<<8)|mouse_report[2]);
        if(accepted==1) {
            ring->b[0xf98u]++; /* mouse report accepted by bridge */
            if(ring->b[9]==3u)ring->b[9]=0x30u;
        }
        if(logged_reports<12u)usb_uart_v142("INGRESS_ACCEPTED",(uint32_t)accepted);
        pi5_usb_native_state_v137.mouse_reports=stats.reports;
        pi5_usb_native_state_v137.mouse_accepted=stats.accepted;
        pi5_usb_native_state_v137.mouse_bad=stats.bad;
      }
      } /* both independent RP1 xHCI controllers */
      if(!completed_this_pass)break;
      } /* bounded, controller-interleaved HID completion drain */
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
  ring->b[9]=0x12u; /* PSCI in flight; core1 writes subsequent stages */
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
  }
  return (int)(int32_t)x0;
}
