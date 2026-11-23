/* SPDX-License-Identifier: MIT
 * Pi5 RP1 two-controller root scan: avoid assuming USB0 only.
 */
#include "pi5_usb_rp1_controller_v137.h"
int pi5_usb_rp1_pick_v137(pi5_rp1_xhci_read32_v129 rd,
   void *ctx,uint64_t *out,unsigned *control,unsigned *rootport){
 if(!rd || !out || !control || !rootport)return -1;
 const uint64_t bases[2]={PI5_RP1_USB0_CANDIDATE,
                         PI5_RP1_USB1_CANDIDATE};
 uint64_t fallback=0;
 unsigned fallback_index=0;
 for(unsigned j=0;j<2u;j++) {
   pi5_rp1_xhci_info_v129_t info={0};
   if(pi5_rp1_xhci_probe_readonly_v129(bases[j],rd,ctx,&info)!=0)
       continue;
   if(!fallback){fallback=bases[j];fallback_index=j;}
   for(unsigned p=1;p<=info.maxports;p++){
       uint32_t v=0;
       if(rd(ctx,bases[j]+(uint64_t)info.cap_length+0x400u+
                     (uint64_t)(p-1u)*0x10u,&v)!=0)
           continue;
       if((v&1u) && v!=UINT32_MAX) {
         *out=bases[j];*control=j;*rootport=p;
         return 1; /* connected real USB device */
       }
   }
 }
 if(fallback){
   *out=fallback;*control=fallback_index;*rootport=0u;
   return 0; /* RP1 xHCI valid, but no physical device attached */
 }
 return -2;
}
