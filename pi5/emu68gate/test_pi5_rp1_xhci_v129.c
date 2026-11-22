/* Pi5 RP1 USB stage-1 (read-only) test.
 * No fake claim of hardware enumeration: inject xHCI MMIO reads. */
#include "pi5_rp1_xhci_v129.h"
#include <stdio.h>
#include <string.h>
static unsigned passed,failed;
#define CK(x) do {if(x) passed++; else {failed++;printf("FAIL line%d %s\n",__LINE__,#x);}}while(0)
struct sample {uint64_t base;uint32_t r[0x500/4u];int fault;};
static int read_reg(void *v,uint64_t addr,uint32_t *out) {
 struct sample *a=(struct sample*)v;
 if(!a || addr<a->base || addr-a->base>=sizeof(a->r) ||
    (addr&3u) || a->fault)return -1;
 *out=a->r[(addr-a->base)/4u];return 0;
}
static void geometry(void) {
 struct sample s={0};s.base=PI5_RP1_USB0_CANDIDATE;
 s.r[0]=0x01200040u;
 s.r[1]=(2u<<24)|(8u<<8)|32u; /* two port caps, eight interrupts, 32 slots */
 s.r[2]=0u;
 s.r[4]=1u<<2; /* 64B xHCI device context */
 s.r[5]=0x2000u;
 s.r[6]=0x1000u;
 s.r[(0x40u+0x400u)/4u]=0x00000201u;
 pi5_rp1_xhci_info_v129_t o={0};
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base,read_reg,&s,&o)==0);
 CK(o.cpu_addr==s.base);
 CK(o.cap_length==0x40u && o.hciversion==0x120u);
 CK(o.maxslots==32u && o.maxports==2u && o.maxintrs==8u);
 CK(o.ctxbytes==64u && o.maxscratchpads==0u);
 CK(o.doorbell_offset==0x2000u && o.runtime_offset==0x1000u);
 CK(o.portsc1==0x00000201u);
 s.r[0]=UINT32_MAX;
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base,read_reg,&s,&o)<0);
 s.r[0]=0x01200040u;s.r[1]=UINT32_MAX;
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base,read_reg,&s,&o)<0);
 s.r[1]=(2u<<24)|(8u<<8)|32u;s.r[5]=s.r[6];
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base,read_reg,&s,&o)<0);
 s.r[5]=0x2000u;s.fault=1;
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base,read_reg,&s,&o)==-2);
 s.fault=0;
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base+0x1000u,read_reg,&s,&o)==-1);
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base,0,&s,&o)==-1);
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base,read_reg,&s,0)==-1);
 s.base=PI5_RP1_USB1_CANDIDATE;
 CK(pi5_rp1_xhci_probe_readonly_v129(s.base,read_reg,&s,&o)==0);
 CK(o.cpu_addr==PI5_RP1_USB1_CANDIDATE);
}
static void mouse_iface(void) {
 /* Valid real-world USB configuration hierarchy: config,
  * keyboard, keyboard EP1, HID descriptor, mouse, HID,
  * mouse interrupt-IN EP2 with three-byte boot report. */
 static const uint8_t cfg[]={
 9,2,0x42,0,2,1,0,0x80,50,
 9,4,0,0,1,3,1,1,0,
 9,0x21,0x11,1,0,1,0x22,0x3f,0,
 7,5,0x81,3,8,0,10,
 9,4,1,0,1,3,1,2,0,
 9,0x21,0x11,1,0,1,0x22,0x34,0,
 7,5,0x82,3,4,0,8
 };
 uint8_t c[sizeof(cfg)];
 memcpy(c,cfg,sizeof(c));
 c[2]=(uint8_t)sizeof(c);c[3]=(uint8_t)(sizeof(c)>>8);
 pi5_rp1_hid_mouse_iface_v129_t o={0};
 CK(pi5_rp1_hid_mouse_config_v129(c,sizeof(c),&o)==0);
 CK(o.interface_num==1 && o.protocol==2 && o.endpoint==0x82 &&
    o.max_packet==4 && o.interval==8);
 c[sizeof(c)-5]=0x02; /* wrong endpoint number/direction? */
 CK(pi5_rp1_hid_mouse_config_v129(c,sizeof(c),&o)<0);
 memcpy(c,cfg,sizeof(c));c[2]=sizeof(c);
 c[sizeof(c)-5]=0x82;
 c[sizeof(c)-4]=2; /* bulk not interrupt */
 CK(pi5_rp1_hid_mouse_config_v129(c,sizeof(c),&o)<0);
 memcpy(c,cfg,sizeof(c));c[2]=sizeof(c);
 c[sizeof(c)-3]=1;c[sizeof(c)-2]=0; /* packet under 3 B */
 CK(pi5_rp1_hid_mouse_config_v129(c,sizeof(c),&o)<0);
 memcpy(c,cfg,sizeof(c));c[2]=sizeof(c);
 c[sizeof(c)-1]=0; /* invalid interrupt polling interval */
 CK(pi5_rp1_hid_mouse_config_v129(c,sizeof(c),&o)<0);
 memcpy(c,cfg,sizeof(c));c[2]=sizeof(c);
 c[34]=0; /* zero-length mouse interface descriptor */
 CK(pi5_rp1_hid_mouse_config_v129(c,sizeof(c),&o)<0);
 memcpy(c,cfg,sizeof(c));c[2]=sizeof(c);
 c[3]=0x7f; /* descriptor total > read buffer */
 CK(pi5_rp1_hid_mouse_config_v129(c,sizeof(c),&o)<0);
 CK(pi5_rp1_hid_mouse_config_v129(0,sizeof(c),&o)<0);
 CK(pi5_rp1_hid_mouse_config_v129(c,sizeof(c),0)<0);
 CK(pi5_rp1_hid_mouse_config_v129(c,6,&o)<0);
}
int main(void) {
 geometry();mouse_iface();
 printf("Pi5 RP1 USB xHCI geometry + HID boot mouse descriptor: %u PASS / %u FAIL\n",passed,failed);
 return failed!=0u;
}
