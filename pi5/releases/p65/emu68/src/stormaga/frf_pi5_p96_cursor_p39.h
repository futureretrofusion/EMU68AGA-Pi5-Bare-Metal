/* SPDX-License-Identifier: MIT
 * P39 Picasso96/VideoCore.card's second HVS list is the hardware mouse.
 * Decode the real Pi4 VC4/VC6 list semantics without writing Pi5 HVS.
 */
#ifndef FRF_PI5_P96_CURSOR_P39_H
#define FRF_PI5_P96_CURSOR_P39_H
#include <stdint.h>
#include <stddef.h>
#include "frf_pi5_vc4shadow_p36.h"
/* An exact 720 vertical-blank readback is required by the original
 * VideoCore.card (VC4 and VC6 both busy poll DISPSTAT1 & 0xfff).
 * Host-tested PAL line conversion, not an unrelated soft timer. */
static inline unsigned frf_p39_hvs_beam(unsigned line){
    unsigned row=line%312u;
    return row>=308u?720u:(row*719u)/308u;
}


typedef struct {
 unsigned x,y,dst_w,dst_h,src_w,src_h,pitch,palette_offset;
 uint32_t guest;
} frf_pi5_p96_cursor_p39_t;

static inline int frf_pi5_p96_cursor_decode_p39(
    const volatile uint8_t *shadow,const frf_p36_plane_t *p,
    frf_pi5_p96_cursor_p39_t *out){
 if(!shadow||!p||!out)return 0;
 const unsigned base=p->layout==6u?0x4000u:0x2000u;
 const unsigned first=base+(unsigned)p->list_word*4u;
 if(first+4u>FRF_P36_SHADOW_LEN)return 0;
 const unsigned n=(frf_p36_readle32(shadow,first)>>24u)&63u;
 if(n<7u||n>48u)return 0;
 const unsigned off=first+n*4u;
 if(off+48u>FRF_P36_SHADOW_LEN)return 0;
 const uint32_t ctrl=frf_p36_readle32(shadow,off);
 if(!(ctrl&UINT32_C(0x40000000)) ||
    (ctrl&UINT32_C(0x80000000)) ||
    (ctrl&15u)!=13u)return 0;
 const unsigned words=(ctrl>>24u)&63u;
 if(words<10u||words>40u||off+words*4u>FRF_P36_SHADOW_LEN)
    return 0;
 const unsigned vc6=p->layout==6u;
 const uint32_t pos0=frf_p36_readle32(shadow,off+4u);
 const unsigned x=pos0&(vc6?0x2fffu:0xfffu);
 const unsigned y=(pos0>>(vc6?16u:12u))&(vc6?0x2fffu:0xfffu);
 const uint32_t dst=frf_p36_readle32(shadow,off+(vc6?12u:8u));
 const uint32_t src=frf_p36_readle32(shadow,off+(vc6?16u:12u));
 const unsigned mask=vc6?0x3fffu:0xfffu;
 const unsigned dw=dst&mask,dh=(dst>>16u)&mask;
 const unsigned sw=src&mask,sh=(src>>16u)&mask;
 const uint32_t bus=frf_p36_readle32(shadow,off+(vc6?6u:5u)*4u);
 const unsigned pitch=frf_p36_readle32(shadow,off+(vc6?8u:7u)*4u);
 const uint32_t pal=frf_p36_readle32(shadow,off+(vc6?9u:8u)*4u);
 const uint32_t palette_off=base+(pal&0x3fffffffu);
 if(!dw||!dh||dw>256u||dh>256u||!sw||!sh||sw>64u||
    sh>64u||pitch<sw||pitch>256u||
    (bus&UINT32_C(0xc0000000))!=UINT32_C(0xc0000000)||
    (pal&UINT32_C(0xc0000000))!=UINT32_C(0xc0000000) ||
    palette_off>FRF_P36_SHADOW_LEN-16u)return 0;
 *out=(frf_pi5_p96_cursor_p39_t){
   x,y,dw,dh,sw,sh,pitch,palette_off,bus&UINT32_C(0x3fffffff)};
 return 1;
}

static inline unsigned frf_pi5_p96_cursor_paint_p39(
    const volatile uint8_t *shadow,const frf_pi5_p96_cursor_p39_t *c,
    frf_p36_fetch_row_fn fetch,void *ctx,
    volatile uint8_t *out,unsigned dstbytes,unsigned outbytes,
    unsigned dw,unsigned dh,unsigned pitch,unsigned order)
{
 if(!shadow||!c||!fetch||!out||
    (dstbytes!=2u&&dstbytes!=4u)||order>1u||
    !dw||!dh||pitch<(uint64_t)dw*dstbytes||
    (uint64_t)pitch*dh>outbytes||c->x>=dw||c->y>=dh||
    !c->dst_w||!c->dst_h||!c->src_w||!c->src_h||
    c->pitch<c->src_w||c->src_h>64u)return 0;
 for(unsigned y=0;y<c->src_h;y++){
    if(!fetch(ctx,(uint64_t)c->guest+(uint64_t)y*c->pitch,c->src_w))
      return 0; /* all rows validated before *any* destination pixel */
 }
 unsigned changed=0;
 const unsigned ymax=c->y+c->dst_h>dh?dh:c->y+c->dst_h;
 const unsigned xmax=c->x+c->dst_w>dw?dw:c->x+c->dst_w;
 for(unsigned y=c->y;y<ymax;y++){
    const unsigned sy=(y-c->y)*c->src_h/c->dst_h;
    const uint8_t *src=fetch(ctx,(uint64_t)c->guest+
                      (uint64_t)sy*c->pitch,c->src_w);
    if(!src)return changed;
    volatile uint8_t *row=out+(uintptr_t)y*pitch;
    for(unsigned x=c->x;x<xmax;x++){
        const unsigned sx=(x-c->x)*c->src_w/c->dst_w;
        const unsigned col=src[sx];
        if(!col||col>=4u)continue; /* 0=transparent, 1..3 colours */
        uint32_t rgba=frf_p36_readle32(shadow,
                             c->palette_offset+col*4u);
        const uint8_t r=(uint8_t)(rgba>>16u);
        const uint8_t g=(uint8_t)(rgba>>8u);
        const uint8_t b=(uint8_t)rgba;
        volatile uint8_t *p=row+(uintptr_t)x*dstbytes;
        if(dstbytes==4u){
           if(!order){p[0]=b;p[1]=g;p[2]=r;}
           else {p[0]=r;p[1]=g;p[2]=b;}
           p[3]=0;
        }else{
           uint16_t pixel=!order?
              (uint16_t)((((uint16_t)r>>3u)<<11u)|
                 (((uint16_t)g>>2u)<<5u)|(b>>3u)):
              (uint16_t)((((uint16_t)b>>3u)<<11u)|
                 (((uint16_t)g>>2u)<<5u)|(r>>3u));
           p[0]=(uint8_t)pixel;p[1]=(uint8_t)(pixel>>8u);
        }
        changed++;
    }
 }
 return changed;
}
#endif
