/* SPDX-License-Identifier: MIT
 * Pi5 RP1 onboard PCIe inbound DMA range: parse Linux firmware FDT
 * /axi/pcie@1000120000 property dma-ranges. Circle's Pi5 driver uses
 * window index 1 (the second 7-word tuple), not VL805's Pi4 mapping.
 * The driver must NOT guess bus-address == CPU-address.
 */
#include "pi5_usb_pi4_dma_fdt_v137.h"
#include <stddef.h>
#include <stdint.h>
#define MAX_DTB 1048576u
#define MAX_LEVEL 64u
static uint32_t be32(const uint8_t*p){
 return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
        ((uint32_t)p[2]<<8)|(uint32_t)p[3];}
static int within(uint32_t at,uint32_t n,uint32_t bytes){
 return at<=bytes && n<=bytes-at;}
static int equals(const uint8_t*name,uint32_t len,const char*s){
 uint32_t i=0;
 while(i<len && s[i] && name[i]==(uint8_t)s[i])i++;
 return i==len && s[i]==0;
}
int pi5_usb_pi4_dma_from_fdt_v137(const void *dtb,
  uint64_t *cpu,uint64_t *pcie,uint64_t *size){
 if(!dtb || !cpu || !pcie || !size)return -1;
 const uint8_t*b=(const uint8_t*)dtb;
 if(be32(b)!=0xd00dfeedu)return -2;
 uint32_t total=be32(b+4),structoff=be32(b+8),stringoff=be32(b+12);
 uint32_t stringlen=be32(b+32),structlen=be32(b+36);
 if(total<40u || total>MAX_DTB ||
    !within(structoff,structlen,total) ||
    !within(stringoff,stringlen,total))return -3;
 const uint8_t*st=b+structoff,*strings=b+stringoff;
 struct context {uint8_t axi,pcie;} stack[MAX_LEVEL]={{0}};
 uint32_t depth=0,pos=0;int found=0;
 uint64_t gotcpu=0,gotpcie=0,gotsize=0;
 while(within(pos,4u,structlen)){
  uint32_t tag=be32(st+pos);pos+=4u;
  if(tag==1u){
   if(depth>=MAX_LEVEL)return -4;
   uint32_t begin=pos;
   while(pos<structlen && st[pos])pos++;
   if(pos>=structlen)return -5;
   uint32_t len=pos-begin;
   pos=(pos+4u)&~3u;
   if(pos>structlen)return -5;
   struct context c={0};
   if(depth==1u && equals(st+begin,len,"axi"))c.axi=1;
   if(depth>0u && stack[depth-1u].axi &&
      equals(st+begin,len,"pcie@1000120000"))c.pcie=1;
   stack[depth++]=c;
  } else if(tag==2u){
    if(!depth)return -6;
    --depth;
  } else if(tag==3u){
    if(!depth || !within(pos,8u,structlen))return -7;
    uint32_t len=be32(st+pos),off=be32(st+pos+4u);
    pos+=8u;
    if(!within(pos,len,structlen) || off>=stringlen)return -7;
    uint32_t n=0;
    while(n<stringlen-off && strings[off+n])n++;
    if(n==stringlen-off)return -7;
    if(stack[depth-1u].pcie &&
       equals(strings+off,n,"dma-ranges")){
      /* Firmware 3 tuples, 7 cells each, 2nd tuple is for onboard RP1.
       * This is exactly the shape and indexing Circle uses on Pi5.
       */
      if(len!=3u*7u*4u)return -8;
      const uint8_t *v=st+pos;
      uint32_t index=7u;
      uint64_t bus=((uint64_t)be32(v+(index+1u)*4u)<<32)|
                          be32(v+(index+2u)*4u);
      uint64_t mem=((uint64_t)be32(v+(index+3u)*4u)<<32)|
                          be32(v+(index+4u)*4u);
      uint64_t bytes=((uint64_t)be32(v+(index+5u)*4u)<<32)|
                          be32(v+(index+6u)*4u);
      if(!bytes || (bus & 4095u) || (mem & 4095u) ||
         (bytes & 4095u) || mem>UINT64_MAX-bytes ||
         bus>UINT64_MAX-bytes)return -9;
      if(found)return -10;
      gotcpu=mem;gotpcie=bus;gotsize=bytes;found=1;
    }
    pos=(pos+len+3u)&~3u;
    if(pos>structlen)return -7;
  } else if(tag==9u){
    if(depth || !found)return -11;
    *cpu=gotcpu;*pcie=gotpcie;*size=gotsize;
    return 0;
  } else if(tag!=4u)return -12;
 }
 return -13;
}
