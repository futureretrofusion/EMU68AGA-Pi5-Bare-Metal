/* SPDX-License-Identifier: GPL-2.0-only
 * P127 USB worker, Pi 5 CPU1 (little endian, MMU off). RP1/PCIe start, DWC3 set-up, fan, thermal and hotkeys are
 * the P125 code unchanged; the USB stack itself is new: u_xhci.c and u_core.c, grown from the H6 build. */
#include "/home/user/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68gate/pi5_kbd_v203.h"
#include "/home/user/Downloads/EMU68AGA_PI5_P104_AGASTORM_OSD_SCANLINES_GAMEPAD_20261216/pi5_host_hotkeys_p104.h"
#include <stdint.h>
#include <stddef.h>
#include "pi5_usb_native_core1_v137.h"
#include "pi5_rp1_pcie_v146.h"
#include "pi5_fan_v168.h"
#include "pi5_thermal_v169.h"
#include "pi5_fan_v171.h"
#include "pi5_clock_v171.h"
#include "u_xhci.h"
#include "u_core.h"
pi5_usb_native_state_v137_t pi5_usb_native_state_v137;
static volatile pi5_usb_ring_v130_t *const ring=(volatile pi5_usb_ring_v130_t *)(uintptr_t)PI5_USB_RING_PA;
void *memcpy(void *d,const void *s,size_t n){ uint8_t *p=(uint8_t*)d; const uint8_t *q=(const uint8_t*)s; while(n--)*p++=*q++; return d; }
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

/* ---- what the stack hands over goes into the shared ring the Amiga side already reads ---- */
static pi5_kbd_state203 keys; static p90_host_keys_t hot;
void u_idle(void){ pi5_usb_diag_pulse_v139(); }
int u_out_mouse(uint8_t b,int dx,int dy)
{
    if(pi5_usb_ring_publish_v130(ring,b,(int8_t)dx,(int8_t)dy,0)==0)return 0;
    ring->b[0xf98u]++; return 1;
}
int u_out_keys(const uint8_t r[8])
{
    uint8_t clean[8]; ring->b[KBD_STATUS203]=3u;
    if(p90_filter_hotkeys(ring,&hot,r,clean)<=0)return 1;
    return pi5_kbd_report203(ring,&keys,clean,8u)!=0;
}
/* NewMouse key codes, down and up, as on the Pi 3 (RC22, direction checked on real hardware there) */
int u_out_wheel(int up)
{
    const uint8_t code=up?0x7bu:0x7au; const unsigned head=ring->b[KBD_HEAD203]&127u,tail=ring->b[KBD_TAIL203]&127u;
    if(ring->b[0xf86u])return 1;                                 /* the picture menu is open */
    if(((tail-head-1u)&127u)<64u)return 0;                       /* real keys come first */
    ring->b[KBD_DATA203+head]=code; ring->b[KBD_DATA203+((head+1u)&127u)]=code|0x80u;
    pi5_usb_ring_barrier_v130(); ring->b[KBD_HEAD203]=(uint8_t)((head+2u)&127u); return 1;
}
static uint8_t pad_state(uint32_t v)                          /* L R U D fire1 fire2 fire3, bit 7 = a pad is there */
{
    return (uint8_t)(((v>>9)&1u)|(v&2u)|((((v>>8)^(v>>9))&1u)<<2)|(((v^(v>>1))&1u)<<3)|(((v>>16)&7u)<<4)|128u);
}
static void pad_out(unsigned at,uint8_t s)
{
    if(ring->b[at+1u]==s)return;
    const uint8_t q=ring->b[at]; ring->b[at]=(uint8_t)((q+1u)|1u); pi5_usb_ring_barrier_v130(); ring->b[at+1u]=s; pi5_usb_ring_barrier_v130(); ring->b[at]=(uint8_t)((q+2u)&0xfeu);
}
static void put32(unsigned at,uint32_t v){ for(unsigned i=0;i<4u;i++)ring->b[at+i]=(uint8_t)(v>>(8u*i)); }
static void telemetry(void)
{
    static uint64_t due; if(u_now()<due)return;
    due=u_now()+u_hz()/10u;
    ring->b[14]=u_st.nmouse; ring->b[52]=(uint8_t)u_st.devs[0]; ring->b[53]=(uint8_t)u_st.devs[1];
    ring->b[9]=(u_st.nmouse||u_st.nkbd||u_st.npad)?0x30u:3u;
    ring->b[0xf92u]=u_st.npad?(uint8_t)(0x80u|u_st.npad):0u; ring->b[0xf93u]=ring->b[0xf99u]=ring->b[0xfa0u]=(uint8_t)u_st.pad;
    for(unsigned i=0;i<4u;i++){ ring->b[0xf94u+i]=(uint8_t)(u_st.pad_id>>(24u-8u*i)); ring->b[0xfa1u+i]=u_st.raw[i]; }
    ring->b[0xf9au]=(uint8_t)u_st.kbd;
    for(unsigned c=0;c<2u;c++){
        ring->b[50u+c]=(uint8_t)u_st.err[c]; ring->b[0xfb0u+c]=(uint8_t)u_st.port_events[c]; ring->b[0xfd0u+c]=(uint8_t)u_st.devs[c];
        put32(0xd04u+0x100u*c,u_st.port_events[c]); put32(0xd08u+0x100u*c,u_st.portsc[c]); put32(0xd44u+0x100u*c,xhc_stat_cc[c]); put32(0xd20u+0x100u*c,xhc_stat_bad[c]);
    }
    volatile uint8_t *t=u_midi+0x800u; unsigned diff=0;         /* the list of devices, for the screen */
    for(unsigned i=0;i<512u;i++){ const uint8_t v=(uint8_t)u_text[i/64u][i%64u]; if(t[i]!=v){ t[i]=v; diff=1; } }
    if(diff){ pi5_usb_ring_barrier_v130(); u_midi[0x15]++; }
}
void pi5_usb_native_core1_main_v137(void) {
   pi5_usb_native_state_v137.core1_stage=1u;ring->b[9]=0x20u;ring->b[12]=1u;pi5_usb_diag_pulse_v139();
   
   /* LE worker must run in EL1 physically identity addressed; original
    * CPU0 BE MMU is core-local and NEVER modified by USB worker. */
   uint64_t currentel=0,sctlr=0;
   __asm__ volatile("mrs %0,CurrentEL":"=r"(currentel));
   if(currentel!=4u){pi5_usb_native_state_v137.error=0xe1u;ring->b[9]=0xe1u;ring->b[13]=0xe1u;return;}
   __asm__ volatile("mrs %0,sctlr_el1":"=r"(sctlr));
   if(sctlr&1u){pi5_usb_native_state_v137.error=0xe2u;ring->b[9]=0xe2u;ring->b[13]=0xe2u;return;}
   if(!valid_ring()){pi5_usb_native_state_v137.error=0xe3u;ring->b[9]=0xe3u;ring->b[13]=0xe3u;return;}
   pi5_usb_native_state_v137.core1_stage=2u;ring->b[9]=0x21u;ring->b[12]=2u;pi5_usb_diag_pulse_v139();
   /* RP1_PCIE_STATUS */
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
   /* DWC3_0_RESULT */
   /* DWC3_1_RESULT */
   /* DWC3_0_ID */
   /* DWC3_1_ID */
   ring->b[18]=(uint8_t)(d0==0 ? 1u:0u);
   ring->b[19]=(uint8_t)(d1==0 ? 1u:0u);
   ring->b[22]=(uint8_t)(d0==0 ? 0u:-d0);
   ring->b[23]=(uint8_t)(d1==0 ? 0u:-d1);
   ring->b[9]=0x23u;
   pi5_usb_diag_pulse_v139();
   u_dma_cpu=pi5_usb_native_state_v137.dma_cpu; u_dma_bus=pi5_usb_native_state_v137.dma_pcie;
   u_midi=(volatile uint8_t*)(uintptr_t)MIDI_PAGE; u_frum=(volatile uint32_t*)(uintptr_t)FRUM_PAGE;
   for(unsigned i=0;i<4096u;i++)u_midi[i]=0;
   u_midi[0]='M'; u_midi[1]='5';
   const uintptr_t base[2]={RP1_ONBOARD_USB0,RP1_ONBOARD_USB1}; const uint8_t there[2]={d0==0,d1==0};
   if(!there[0]&&!there[1]){ pi5_usb_native_state_v137.error=0xeau; ring->b[9]=ring->b[13]=0xeau; }
   u_core_start(base,there);
   ring->b[9]=3u; if(there[0]||there[1])ring->b[13]=0u;
   for(;;){
      u_core_poll(); telemetry();
      pad_out(0xf90u,u_st.npad?pad_state(h6_pad_port[1]):0u);        /* first pad: joystick port */
      pad_out(0xf88u,h6_pad_port[0]?pad_state(h6_pad_port[0]):0u);   /* second pad: mouse port, only while it is used */
      __asm__ volatile("yield");
   }
}
