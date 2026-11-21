/* SPDX-License-Identifier: MIT */
#include "kick_fdt.h"
#include <stdint.h>
#include <stddef.h>
#define FDT_MAGIC UINT32_C(0xd00dfeed)
#define FDT_BEGIN 1u
#define FDT_END_NODE 2u
#define FDT_PROP 3u
#define FDT_NOP 4u
#define FDT_END 9u
#define FDT_MAX_BYTES (1024u*1024u)
static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
           ((uint32_t)p[2]<<8)|p[3];
}
static int slice(uint32_t off,uint32_t n,uint32_t total) {
    return off<=total && n<=total-off;
}
static int name_matches(const uint8_t *p,uint32_t max,
                        const char *name) {
    uint32_t i=0u;
    while(name[i] && i<max && p[i]==(uint8_t)name[i]) i++;
    return !name[i] && i<max && (p[i]==0u || p[i]=='@');
}
static int prop_eq(const uint8_t *p,uint32_t max,const char *name) {
    uint32_t i=0u;
    while(name[i] && i<max && p[i]==(uint8_t)name[i]) i++;
    return !name[i] && i<max && p[i]==0u;
}
static int read_addr(const uint8_t *p,uint32_t n,uint64_t *out) {
    if(n==4u) {*out=be32(p);return 0;}
    if(n==8u) {*out=((uint64_t)be32(p)<<32)|be32(p+4u);return 0;}
    return -1;
}
int pi5_fdt_initrd(const void *dtb,uint64_t *start,uint64_t *end) {
    if(start) *start=0u;
    if(end) *end=0u;
    if(!dtb || !start || !end) return -1;
    const uint8_t *base=(const uint8_t*)dtb;
    if(be32(base)!=FDT_MAGIC) return -2;
    const uint32_t total=be32(base+4u);
    if(total<40u || total>FDT_MAX_BYTES) return -3;
    const uint32_t struct_off=be32(base+8u);
    const uint32_t strings_off=be32(base+12u);
    const uint32_t strings_len=be32(base+32u);
    const uint32_t struct_len=be32(base+36u);
    if((struct_off&3u)|| (strings_off&3u) ||
       !slice(struct_off,struct_len,total) ||
       !slice(strings_off,strings_len,total)) return -4;
    const uint8_t *structure=base+struct_off;
    const uint8_t *strings=base+strings_off;
    uint32_t pos=0u;
    uint32_t depth=0u;
    uint32_t chosen_depth=0u;
    uint32_t found=0u;
    uint64_t s=0u,e=0u;
    while(pos+4u<=struct_len) {
        uint32_t tag=be32(structure+pos);pos+=4u;
        if(tag==FDT_BEGIN) {
            const uint32_t first=pos;
            while(pos<struct_len && structure[pos]!=0u) pos++;
            if(pos>=struct_len) return -5;
            const uint32_t len=pos-first;
            pos=(pos+4u)&~3u; /* includes NUL */
            if(pos>struct_len || depth>64u) return -5;
            depth++;
            if(depth==2u && name_matches(structure+first,len+1u,"chosen"))
                chosen_depth=depth;
        } else if(tag==FDT_END_NODE) {
            if(!depth) return -6;
            if(depth==chosen_depth) chosen_depth=0u;
            depth--;
        } else if(tag==FDT_PROP) {
            if(!slice(pos,8u,struct_len)) return -7;
            uint32_t n=be32(structure+pos);
            uint32_t nameoff=be32(structure+pos+4u);
            pos+=8u;
            if(!slice(pos,n,struct_len)||nameoff>=strings_len)
                return -7;
            const uint8_t *value=structure+pos;
            pos=(pos+n+3u)&~3u;
            if(pos>struct_len) return -7;
            if(chosen_depth!=2u || depth!=2u) continue;
            const uint8_t *name=strings+nameoff;
            const uint32_t max=strings_len-nameoff;
            uint32_t k=0u;
            while(k<max && name[k]!=0u) k++;
            if(k==max) return -8;
            if(prop_eq(name,max,"linux,initrd-start") ||
               prop_eq(name,max,"initrd-start")) {
                if(read_addr(value,n,&s)!=0) return -9;
                found|=1u;
            } else if(prop_eq(name,max,"linux,initrd-end") ||
                      prop_eq(name,max,"initrd-end")) {
                if(read_addr(value,n,&e)!=0) return -9;
                found|=2u;
            }
        } else if(tag==FDT_END) {
            if(found!=3u || !s || e<=s) return -10;
            *start=s;*end=e;return 0;
        } else if(tag!=FDT_NOP) {
            return -11;
        }
    }
    return -12;
}
