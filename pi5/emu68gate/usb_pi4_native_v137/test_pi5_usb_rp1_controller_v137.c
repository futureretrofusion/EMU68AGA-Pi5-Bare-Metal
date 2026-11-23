#include "pi5_usb_rp1_controller_v137.h"
#include <stdint.h>
#include <stdio.h>
static unsigned pass,fail;
#define CK(x) do{if(x)pass++;else{fail++;printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static uint32_t c0[0x500/4],c1[0x500/4];
static int rd(void*ctx,uint64_t addr,uint32_t *v){
  (void)ctx;
  uint64_t base=PI5_RP1_USB0_CANDIDATE;
  uint32_t *regs=c0;
  if(addr>=PI5_RP1_USB1_CANDIDATE &&
     addr<PI5_RP1_USB1_CANDIDATE+0x500){
      base=PI5_RP1_USB1_CANDIDATE;regs=c1;
  }
  if(addr<base || addr-base>=0x500u || ((addr-base)&3u))return -1;
  *v=regs[(addr-base)/4u];return 0;
}
static void init(uint32_t*r){
  r[0]=0x01200040u;r[1]=(2u<<24)|(8u<<8)|32u;
  r[4]=4u;r[5]=0x2000u;r[6]=0x1000u;
  r[(0x40+0x400)/4]=0x200u; /* port1 no device */
  r[(0x40+0x410)/4]=0x200u; /* port2 no device */
}
int main(void){
 init(c0);init(c1);
 uint64_t base=0;unsigned controller=99,port=99;
 CK(pi5_usb_rp1_pick_v137(rd,0,&base,&controller,&port)==0);
 CK(base==PI5_RP1_USB0_CANDIDATE && controller==0 && port==0);
 c1[(0x40+0x410)/4]=0x201u;
 CK(pi5_usb_rp1_pick_v137(rd,0,&base,&controller,&port)==1);
 CK(base==PI5_RP1_USB1_CANDIDATE && controller==1 && port==2);
 c0[(0x40+0x400)/4]=0x201u;
 CK(pi5_usb_rp1_pick_v137(rd,0,&base,&controller,&port)==1);
 CK(controller==0 && port==1);
 c0[0]=UINT32_MAX;
 CK(pi5_usb_rp1_pick_v137(rd,0,&base,&controller,&port)==1);
 CK(controller==1 && port==2);
 c1[0]=UINT32_MAX;
 CK(pi5_usb_rp1_pick_v137(rd,0,&base,&controller,&port)==-2);
 CK(pi5_usb_rp1_pick_v137(rd,0,0,&controller,&port)<0);
 CK(pi5_usb_rp1_pick_v137(0,0,&base,&controller,&port)<0);
 printf("Pi5 RP1 USB0/USB1 controller choice: %u PASS / %u FAIL\n",pass,fail);
 return !!fail;
}
