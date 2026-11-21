#include <stdio.h>
#include <stdint.h>
#include "pi5_guest_sync_read_v118.h"
#include "pi5_aga_sync_mmio_v91.h"
static unsigned ok,bad;
#define CHK(expr) do{if(expr)ok++;else {bad++;printf("FAIL line %d: %s\n",__LINE__,#expr);}}while(0)
static uint64_t r[31];
static pi5_guest_read_v118_t d;
#define ESR UINT64_C(0x96000007) /* EC=0x25 EL1 data abort L3 translation */
int main(void){
 r[16]=UINT64_C(0xdff000);
 CHK(pi5_guest_read_decode_v118(0x39400205u,ESR,0xdff000u,r,&d));
 CHK(d.addr==0xdff000u && d.size==1u && d.reg==5u && !d.writeback);
 CHK(pi5_guest_read_decode_v118(0x79400606u,ESR,0xdff002u,r,&d));
 CHK(d.size==2u && d.reg==6u);
 CHK(pi5_guest_read_decode_v118(0xb9400607u,ESR,0xdff004u,r,&d));
 CHK(d.size==4u && d.reg==7u);
 CHK(pi5_guest_read_decode_v118(0x39c00208u,ESR,0xdff000u,r,&d));
 CHK(d.extend==1u);
 CHK(pi5_guest_read_decode_v118(0x79c00609u,ESR,0xdff002u,r,&d));
 CHK(d.extend==1u);
 CHK(pi5_guest_read_decode_v118(0x3980020au,ESR,0xdff000u,r,&d));
 CHK(d.extend==2u);
 CHK(pi5_guest_read_decode_v118(0x7980020bu,ESR,0xdff000u,r,&d));
 CHK(d.extend==2u);
 CHK(pi5_guest_read_decode_v118(0xb980020cu,ESR,0xdff000u,r,&d));
 CHK(d.extend==2u);
 CHK(pi5_guest_read_decode_v118(0x38401605u,ESR,0xdff000u,r,&d));
 CHK(d.writeback==1u && d.new_base==0xdff001u);
 CHK(pi5_guest_read_decode_v118(0x78402e05u,ESR,0xdff002u,r,&d));
 CHK(d.writeback==1u && d.new_base==0xdff002u);
 CHK(pi5_guest_read_decode_v118(0x78404205u,ESR,0xdff004u,r,&d));
 CHK(!d.writeback && d.size==2u);
 r[1]=0x1au;
 CHK(pi5_guest_read_decode_v118(0x38616a05u,ESR,0xdff01au,r,&d));
 CHK(d.addr==0xdff01au && d.size==1u);
 r[16]=UINT64_C(0xbfed01);
 CHK(pi5_guest_read_decode_v118(0x39400205u,ESR,0xbfed01u,r,&d));
 CHK(d.size==1u);
 CHK(!pi5_guest_read_decode_v118(0x79400205u,ESR,0xbfed01u,r,&d)); /* CIA only byte */
 CHK(!pi5_guest_read_decode_v118(0x39400205u,ESR|0x40u,0xbfed01u,r,&d)); /* write */
 CHK(!pi5_guest_read_decode_v118(0x39400205u,ESR+8u,0xbfed01u,r,&d)); /* permission rather than translation */
 CHK(!pi5_guest_read_decode_v118(0xf9400205u,ESR,0xbfed01u,r,&d)); /* LDR X */
 CHK(!pi5_guest_read_decode_v118(0x39400205u,ESR,0xbfed02u,r,&d)); /* wrong FAR */
 CHK(pi5_guest_read_value_v118(0xffu,1u,1u)==UINT64_C(0x00000000ffffffff));
 CHK(pi5_guest_read_value_v118(0xffu,1u,2u)==UINT64_C(0xffffffffffffffff));
 CHK(pi5_guest_read_value_v118(0x80ffu,2u,1u)==UINT64_C(0x00000000ffff80ff));
 CHK(pi5_guest_read_value_v118(0x80ffu,2u,2u)==UINT64_C(0xffffffffffff80ff));
 CHK(pi5_guest_read_value_v118(0xffffffffu,4u,0u)==UINT64_C(0xffffffff));
 /* v118 guest L3 invalid PTE changes WnR=1 fault IFSC from 0xF to 0x7.
  * Preserve the existing exact native STRH write decoder! */
 {
   pi5_custom_write_v89_t w={0};
   for(unsigned i=0;i<31u;i++)r[i]=0u;
   r[16]=UINT64_C(0xdff024);r[7]=UINT64_C(0x8002);
   CHK(pi5_custom_decode_v89(UINT32_C(0x79000207),
         UINT64_C(0x96000047),UINT64_C(0xdff024),r,&w)==1);
   CHK(w.addr==0xdff024u && w.size==2u && w.value==0x8002u);
 }

 printf("Pi5 v118 exact AArch64 MMIO LDR decoder: %u PASS %u FAIL\n",ok,bad);
 return bad!=0;
}
