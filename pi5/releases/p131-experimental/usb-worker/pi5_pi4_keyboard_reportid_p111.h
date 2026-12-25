/* SPDX-License-Identifier: GPL-2.0-only
 * Pi5 P111: port of Pi4 R166 report-ID finder, source:
 * frf_xhci/frf_xhci_hid.c, frf_pi4_find_report_id().
 * Report IDs must be declared INSIDE a Keyboard application collection.
 * Never guess report ID from the first byte of a boot keyboard packet.
 */
#ifndef PI5_PI4_KEYBOARD_REPORTID_P111_H
#define PI5_PI4_KEYBOARD_REPORTID_P111_H
#include <stdint.h>
static inline uint8_t p111_pi4_find_keyboard_report_id(
                        const uint8_t *desc,unsigned len) {
 unsigned page=0,usage=0,depth=0,active=0;
 uint8_t id=0;
 if(!desc||len>4096u)return 0;
 for(unsigned i=0;i<len;){
  unsigned b=desc[i++];
  if(b==0xfeu){
   if(i+2u>len)break;
   unsigned n=desc[i];i+=2u;
   if(n>len-i)break;
   i+=n;continue;
  }
  unsigned sz=b&3u;if(sz==3u)sz=4u;
  if(sz>len-i)break;
  unsigned value=0;
  for(unsigned j=0;j<sz;j++)value|=(unsigned)desc[i+j]<<(j*8u);
  i+=sz;
  unsigned type=(b>>2u)&3u,tag=(b>>4u)&15u;
  if(type==1u&&tag==0u)page=value;
  else if(type==2u&&tag==0u)usage=value;
  else if(type==0u&&tag==10u){
   if(depth==0u)active=(value==1u&&page==1u&&usage==6u);
   ++depth;
  } else if(type==0u&&tag==12u){
   if(depth)--depth;
   if(!depth)active=0;
  } else if(type==1u&&tag==8u&&active&&value&&value<256u){
   id=(uint8_t)value;break;
  }
 }
 return id;
}
static inline int p111_pi4_normalize_keyboard_report(
            uint8_t *report,unsigned *len,uint8_t declared_id){
 if(!report||!len)return 0;
 if(*len==8u)return 1; /* boot protocol; NEVER trim */
 if(*len==9u && declared_id && report[0]==declared_id) {
  for(unsigned i=0;i<8;i++)report[i]=report[i+1u];
  *len=8u;
  return 1;
 }
 return 0;
}
#endif
