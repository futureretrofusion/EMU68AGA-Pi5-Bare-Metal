/* SPDX-License-Identifier: MIT
 * Parse firmware Pi5 RP1/DWC3 USB nodes without touching PCIe/MMIO.
 * Owns no USB controller, all accesses are bounded FDT byte reads.
 */
#include "pi5_rp1_fdt_v129.h"
#include <stddef.h>
#include <stdint.h>
#define MAX_DTB 1048576u
#define MAX_DEPTH 64u
static uint32_t u32be(const uint8_t *p) {
 return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
        ((uint32_t)p[2]<<8)|(uint32_t)p[3];
}
static int in_range(uint32_t pos,uint32_t n,uint32_t len){
 return pos<=len && n<=len-pos;
}
static int eqname(const uint8_t *p,uint32_t n,const char *want){
 uint32_t i=0;while(i<n && want[i] && p[i]==(uint8_t)want[i])i++;
 return i<n && !want[i] && !p[i];
}
static int starts(const uint8_t *p,uint32_t n,const char *want) {
 uint32_t i=0;while(want[i] && i<n && p[i]==(uint8_t)want[i])i++;
 return !want[i];
}
static int match_compat(const uint8_t *p,uint32_t n,const char *want){
 /* FDT compatible is a NUL-separated string list */
 uint32_t x=0;
 while(x<n) {
   uint32_t end=x;
   while(end<n && p[end])end++;
   if(end==n)return 0;
   if(starts(p+x,end-x,want))return 1;
   x=end+1u;
 }
 return 0;
}
typedef struct {uint8_t rp1,usb,dwc3,usb0,usb1;} node_t;
int pi5_rp1_fdt_usb_v129(const void *dtb,pi5_rp1_fdt_usb_v129_t *out){
 if(!dtb || !out)return -1;
 const uint8_t *b=(const uint8_t*)dtb;
 if(u32be(b)!=0xd00dfeedu)return -2;
 const uint32_t total=u32be(b+4);
 if(total<40u || total>MAX_DTB)return -3;
 const uint32_t so=u32be(b+8), ss=u32be(b+12);
 const uint32_t sl=u32be(b+36), nl=u32be(b+32);
 if((so&3u)||(ss&3u)||!in_range(so,sl,total)||
     !in_range(ss,nl,total))return -4;
 const uint8_t *st=b+so,*names=b+ss;
 pi5_rp1_fdt_usb_v129_t tmp={0};
 node_t nodes[MAX_DEPTH]={0};
 uint32_t pos=0,depth=0;
 while(pos+4u<=sl){
   uint32_t tag=u32be(st+pos);pos+=4u;
   if(tag==1u){
      if(depth>=MAX_DEPTH)return -5;
      uint32_t begin=pos;
      while(pos<sl && st[pos])pos++;
      if(pos>=sl)return -6;
      uint32_t n=pos-begin;
      if(!in_range(pos,1u,sl))return -6;
      pos=(pos+4u)&~3u;
      if(pos>sl)return -6;
      node_t q={0};
      if(starts(st+begin,n,"usb@")){
         q.usb=1;
         if(starts(st+begin,n,"usb@200000"))q.usb0=1;
         if(starts(st+begin,n,"usb@300000"))q.usb1=1;
      }
      nodes[depth++]=q;
   }else if(tag==2u){
      if(!depth)return -7;
      node_t q=nodes[depth-1u];
      if(q.rp1)tmp.rp1_nodes++;
      if(q.usb && q.dwc3) {
        int rp1parent=0;
        for(uint32_t d=0;d+1u<depth;d++)
            if(nodes[d].rp1)rp1parent=1;
        if(rp1parent) {
          tmp.dwc3_usb_nodes++;
          if(q.usb0)tmp.usb0_named++;
          if(q.usb1)tmp.usb1_named++;
        }
      }
      --depth;
   }else if(tag==3u) {
      if(!in_range(pos,8u,sl) || !depth)return -8;
      uint32_t n=u32be(st+pos),nameoff=u32be(st+pos+4u);
      pos+=8u;
      if(!in_range(pos,n,sl) || nameoff>=nl)return -8;
      const uint8_t *np=names+nameoff;
      uint32_t ns=0;
      while(ns<nl-nameoff && np[ns])ns++;
      if(ns==nl-nameoff)return -8;
      if(eqname(np,ns+1u,"compatible")) {
          if(match_compat(st+pos,n,"raspberrypi,rp1"))nodes[depth-1u].rp1=1;
          if(match_compat(st+pos,n,"snps,dwc3"))nodes[depth-1u].dwc3=1;
      }
      pos=(pos+n+3u)&~3u;
      if(pos>sl)return -9;
   }else if(tag==9u) {
      if(depth)return -10;
      *out=tmp;
      return 0;
   }else if(tag!=4u) return -11;
 }
 return -12;
}
