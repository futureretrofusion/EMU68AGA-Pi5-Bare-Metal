/* SPDX-License-Identifier: MIT
 * BCM2712 onboard RP1 non-resetting PCIe repair. Register fields
 * cross-checked against Circle bcmpciehostbridge.cpp and Linux RP1 BAR layout.
 * All writes bounded to onboard root + identified RP1 config space.
 */
#ifndef FRF_RP1_PCIE_V146_H
#define FRF_RP1_PCIE_V146_H
#include <stdint.h>
#define R146_ROOT UINT64_C(0x1000120000)
#define R146_CFG (R146_ROOT+0x8000u)
#define R146_USB0 UINT64_C(0x1f00200000)
#define R146_USB1 UINT64_C(0x1f00300000)
typedef uint32_t (*r146_read)(uint64_t);
typedef void (*r146_write)(uint64_t,uint32_t);
typedef void (*r146_write16)(uint64_t,uint16_t);
typedef void (*r146_diag)(unsigned,uint32_t);
static inline int r146_bad(uint32_t x){return x==0xdeaddeadu||x==0xffffffffu;}
static inline int r146_dwc(uint32_t x){
 uint32_t f=x&0xffff0000u;
 return f==0x55330000u||f==0x33310000u||f==0x33320000u;
}
static inline int r146_init(r146_read rd,r146_write wr,r146_write16 w16,r146_diag diag,
 uint64_t cpu,uint64_t bus,uint64_t size) {
 const uint64_t R=R146_ROOT,C=R146_CFG;
 uint32_t st=rd(R+0x4068),root=rd(R),cl=rd(R+8),ht=rd(R+0xcu);
 diag(32,root);diag(36,cl);
 if((st&0xb0u)!=0xb0u||r146_bad(root)||(root&0xffffu)!=0x14e4u||
   (cl>>8)!=0x060400u||((ht>>16)&0x7fu)!=1u)return -1;
 if(cpu!=0||size<(32u<<20)||size>UINT64_C(0x1000000000)||
    (size&(size-1u))||(bus&(size-1u))||bus>UINT64_MAX-size)return -2;
 unsigned lg=0;for(uint64_t n=size;n>1;n>>=1)lg++;
 /* Match Circle's FDT inbound BAR2 and SCB0 size. CPU aperture must be zero-based. */
 uint32_t lo=(uint32_t)bus|(lg-15u),hi=(uint32_t)(bus>>32);
 uint32_t misc=rd(R+0x4008),remap=rd(R+0x40b4),remaphi=rd(R+0x40b8);
 if(r146_bad(misc)||r146_bad(remap)||r146_bad(remaphi))return -3;
 /* Configure bus numbering first; no reset or PHY changes. */
 uint32_t buses=rd(R+0x18);
 if(r146_bad(buses))return -3;
 wr(R+0x18,(buses&0xff000000u)|0x00010100u);
 if((rd(R+0x18)&0xffffffu)!=0x010100u)return -4;
 wr(R+0x9000,0x100000u);
 uint32_t id=rd(C),epcl=rd(C+8),epht=rd(C+0xcu);
 diag(40,id);diag(44,epcl);
 if(id!=0x00011de4u||(epcl>>8)!=0x020000u||((epht>>16)&0x7fu)!=0)return -5;
 uint32_t cmd=rd(C+4),rcmd=rd(R+4),bar0=rd(C+0x10),bar1=rd(C+0x14),bar2=rd(C+0x18);
 if(r146_bad(cmd)||r146_bad(rcmd)||r146_bad(bar0)||r146_bad(bar1)||r146_bad(bar2))return -6;
 /* Real RP1 has independent 32-bit BAR0/1/2 (16KiB/4MiB/64KiB). */
 if((bar0&7u)||(bar1&7u)||(bar2&7u))return -7;
 /* Disable endpoint memory and DMA before changing translation. */
 w16(C+4,(uint16_t)(cmd&~6u));
 if(rd(C+4)&6u)return -8;
 /* CPU 0x1f00000000..0x1f007fffff -> PCI 0..0x7fffff.
  * Broadcom outbound MB base/limit, preserving unrelated bits. */
 uint32_t bl=rd(R+0x4070),bh=rd(R+0x4080),lh=rd(R+0x4084);
 if(r146_bad(bl)||r146_bad(bh)||r146_bad(lh))return -9;
 wr(R+0x400c,0);wr(R+0x4010,0);
 wr(R+0x4070,(bl&~0xfff0fff0u)|0x00700000u);
 wr(R+0x4080,(bh&~255u)|0x1fu);
 wr(R+0x4084,(lh&~255u)|0x1fu);
 /* PCI bridge non-prefetchable memory 0..7fffff. */
 wr(R+0x20,0x00700000u);
 wr(C+0x10,0x00410000u);wr(C+0x14,0);wr(C+0x18,0x00400000u);
 diag(48,rd(C+0x14));diag(52,rd(R+0x4070));
 if((rd(C+0x10)&~15u)!=0x410000u||(rd(C+0x14)&~15u)!=0||
    (rd(C+0x18)&~15u)!=0x400000u||rd(R+0x400c)||rd(R+0x4010)||
    (rd(R+0x4070)&0xfff0fff0u)!=0x00700000u||
    (rd(R+0x4080)&255u)!=0x1fu||(rd(R+0x4084)&255u)!=0x1fu||
    (rd(R+0x20)&0xfff0fff0u)!=0x00700000u)return -10;
 /* Inbound DMA mapping from actual FDT, never guess identity. */
 wr(R+0x4034,lo);wr(R+0x4038,hi);
 wr(R+0x40b4,(remap&~0xfffff000u)|1u);
 wr(R+0x40b8,remaphi&~255u);
 wr(R+0x4008,(misc&~0xf8000000u)|((lg-15u)<<27)|0x3000u);
 if(rd(R+0x4034)!=lo||rd(R+0x4038)!=hi||(rd(R+0x40b4)&0xfffff001u)!=1u||(rd(R+0x40b8)&255u)||
    (rd(R+0x4008)&0xf8003000u)!=(((lg-15u)<<27)|0x3000u))return -11;
 /* Enable memory decode first, verify real controller ID before DMA. */
 w16(R+4,(uint16_t)(rcmd|6u));w16(C+4,(uint16_t)((cmd&~4u)|2u));
 if((rd(R+4)&6u)!=6u||(rd(C+4)&6u)!=2u)return -12;
 uint32_t d0=rd(R146_USB0+0xc120u),d1=rd(R146_USB1+0xc120u);
 diag(56,d0);
 if(!r146_dwc(d0)&&!r146_dwc(d1))return -13;
 w16(C+4,(uint16_t)(cmd|6u));
 if((rd(C+4)&6u)!=6u)return -14;
 return 0;
}
#endif
