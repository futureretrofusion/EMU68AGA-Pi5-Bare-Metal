/* SPDX-License-Identifier: MIT
 * FRF Pi5 P36: legacy Pi4 Picasso96 VideoCore.card shadow register file,
 * 50Hz vblank and dual VC4/VC6 display-list decode. No MMIO side effects.
 */
#ifndef FRF_PI5_VC4SHADOW_P36_H
#define FRF_PI5_VC4SHADOW_P36_H
#include <stdint.h>
#include <stddef.h>
#define FRF_P36_SHADOW_PHYS UINT64_C(0x02800000)
#define FRF_P36_GUEST_HVS_VA UINT64_C(0xf2400000)
#define FRF_P36_SHADOW_LEN 65536u
#define FRF_P36_STAT1_OFFSET 0x58u
#define FRF_P36_DISPLIST1_OFFSET 0x24u
#define FRF_P36_PAL_LINES 312u
#define FRF_P36_HDMI_LINES 720u
typedef struct {
 uint8_t layout,fmt,pixel_order,bpp;
 uint16_t x,y,w,h,src_w,src_h,palette_offset;
 uint32_t source_guest,pitch,list_word;
} frf_p36_plane_t;
static inline uint32_t frf_p36_readle32(const volatile uint8_t *b,size_t o){
 return (uint32_t)b[o] | ((uint32_t)b[o+1u]<<8u) |
       ((uint32_t)b[o+2u]<<16u)|((uint32_t)b[o+3u]<<24u);
}
static inline void frf_p36_writele32(volatile uint8_t *b,size_t o,uint32_t x){
 b[o]=(uint8_t)x;b[o+1u]=(uint8_t)(x>>8u);
 b[o+2u]=(uint8_t)(x>>16u);b[o+3u]=(uint8_t)(x>>24u);
}
static inline unsigned frf_p36_hvs_beam(unsigned line){
 line%=FRF_P36_PAL_LINES;
 return (line==FRF_P36_PAL_LINES-1u)?FRF_P36_HDMI_LINES:
     ((line*FRF_P36_HDMI_LINES)/(FRF_P36_PAL_LINES-1u));
}
static inline void frf_p36_hvs_tick(volatile uint8_t *shadow,unsigned line){
 frf_p36_writele32(shadow,FRF_P36_STAT1_OFFSET,
                   (2u<<13u)|frf_p36_hvs_beam(line));
}
static inline int frf_p36_decode_layout(const volatile uint8_t *b,
                                     unsigned layout,frf_p36_plane_t *p){
 const uint32_t list=frf_p36_readle32(b,FRF_P36_DISPLIST1_OFFSET);
 if(list>=4096u)return 0; /* actual VideoCore dlist RAM: 4096 words */
 const unsigned base=layout==6u?0x4000u:0x2000u;
 const unsigned off=base+list*4u;
 if(off+64u>FRF_P36_SHADOW_LEN)return 0;
 const uint32_t ctrl=frf_p36_readle32(b,off);
 if(!(ctrl&UINT32_C(0x40000000)) || (ctrl&UINT32_C(0x80000000)))return 0;
 const unsigned words=(ctrl>>24u)&63u;
 const unsigned unity=(ctrl&(layout==6u?0x8000u:0x10u))!=0u;
 if(words<(layout==6u?(unity?8u:9u):(unity?7u:8u)) ||
    words>48u||off+words*4u>FRF_P36_SHADOW_LEN)return 0;
 const unsigned fmt=ctrl&(layout==6u?31u:15u);
 const unsigned bpp=fmt==13u?1u:(fmt==2u||fmt==4u)?2u:
                    fmt==5u?3u:fmt==7u?4u:0u;
 if(!bpp)return 0;
 const uint32_t pos=frf_p36_readle32(b,off+4u);
 const uint32_t coordmask=layout==6u?0x2fffu:0xfffu;
 const unsigned x=pos&coordmask;
 const unsigned y=(pos>>(layout==6u?16u:12u))&coordmask;
 const uint32_t dstsz=frf_p36_readle32(b,off+(layout==6u?12u:8u));
 const uint32_t srcsz=unity?dstsz:
               frf_p36_readle32(b,off+(layout==6u?16u:12u));
 const unsigned size_mask=layout==6u?0x3fffu:0xfffu;
 const unsigned w=dstsz&size_mask,h=(dstsz>>16u)&size_mask;
 const unsigned sw=srcsz&size_mask,sh=(srcsz>>16u)&size_mask;
 const unsigned ai=layout==6u?(unity?5u:6u):(unity?4u:5u);
 const unsigned pi=layout==6u?(unity?7u:8u):(unity?6u:7u);
 const uint32_t bus=frf_p36_readle32(b,off+ai*4u);
 const uint32_t pitch=frf_p36_readle32(b,off+pi*4u);
 if(!w||!h||!sw||!sh||w>2048u||h>1536u||sw>2048u||
    sh>1536u||x>4096u||y>4096u||pitch<sw*bpp||
    pitch>16384u||(uint64_t)pitch*sh>UINT32_C(32*1024*1024)||
    (bus&UINT32_C(0xc0000000))!=UINT32_C(0xc0000000))return 0;
 const unsigned pal=base+0x300u*4u;
 if(fmt==13u && pal+1024u>FRF_P36_SHADOW_LEN)return 0;
 *p=(frf_p36_plane_t){.layout=(uint8_t)layout,
   .fmt=(uint8_t)fmt,.pixel_order=(uint8_t)((ctrl>>13u)&3u),
   .bpp=(uint8_t)bpp,.x=(uint16_t)x,.y=(uint16_t)y,
   .w=(uint16_t)w,.h=(uint16_t)h,
   .src_w=(uint16_t)sw,.src_h=(uint16_t)sh,
   .palette_offset=(uint16_t)pal,
   .source_guest=bus&UINT32_C(0x3fffffff),
   .pitch=pitch,.list_word=list};
 return 1;
}
static inline int frf_p36_decode_primary(const volatile uint8_t *b,
                                          frf_p36_plane_t *p){
 if(!b||!p)return 0;
 /* Pi5 FDT compatible brcm,bcm2712-vc6 is NOT recognized by the old
  * P96 main.c VC5-only check; VC4 (+0x2000) is expected. */
 return frf_p36_decode_layout(b,4u,p) || frf_p36_decode_layout(b,6u,p);
}
static inline void frf_p36_rgb(const uint8_t *s,unsigned fmt,
       unsigned order,unsigned layout,const volatile uint8_t *shadow,
       unsigned paloffset,uint8_t *r,uint8_t *g,uint8_t *b){
 if(fmt==13u){
  const uint32_t argb=frf_p36_readle32(shadow,paloffset+(unsigned)s[0]*4u);
  *r=(uint8_t)(argb>>16u);*g=(uint8_t)(argb>>8u);*b=(uint8_t)argb;
 } else if(fmt==2u||fmt==4u) {
  const uint16_t v=(uint16_t)((uint16_t)s[0]|((uint16_t)s[1]<<8u));
  const unsigned vr=order==3u?v&31u:(v>>11u)&31u;
  const unsigned vb=order==3u?(v>>11u)&31u:v&31u;
  const unsigned vg=fmt==4u?(v>>5u)&63u:(v>>5u)&31u;
  *r=(uint8_t)((vr<<3u)|(vr>>2u));
  *g=fmt==4u?(uint8_t)((vg<<2u)|(vg>>4u)):
               (uint8_t)((vg<<3u)|(vg>>2u));
  *b=(uint8_t)((vb<<3u)|(vb>>2u));
 } else if(fmt==5u) {
  *r=s[order==3u?0u:2u]; *g=s[1]; *b=s[order==3u?2u:0u];
 } else if(fmt==7u){
  if(order==0u){*r=s[1];*g=s[2];*b=s[3];}
  else if(order==1u){*r=s[3];*g=s[2];*b=s[1];}
  else if((order==2u&&layout==4u)||(order==3u&&layout==6u)){
   *r=s[0];*g=s[1];*b=s[2];
  } else {*r=s[2];*g=s[1];*b=s[0];}
 } else *r=*g=*b=0u;
}
/* Return a pointer to an authenticated contiguous source row. */
typedef const uint8_t *(*frf_p36_fetch_row_fn)(void *ctx,
                                     uint64_t guest,unsigned bytes);
static inline int frf_p36_render_frame(
    const frf_p36_plane_t *p,const volatile uint8_t *shadow,
    frf_p36_fetch_row_fn fetch,void *ctx,
    volatile uint8_t *out,
    unsigned dstbytes,unsigned outbytes,unsigned dw,
    unsigned dh,unsigned pitch,unsigned order)
{
    if(!p||!shadow||!fetch||!out ||
       (dstbytes!=2u&&dstbytes!=4u) ||
       order>1u || !dw || !dh || dw>4096u || dh>2160u ||
       pitch<(uint64_t)dw*dstbytes ||
       (uint64_t)pitch*dh>outbytes ||
       p->x>=dw || p->y>=dh ||
       !p->src_w||!p->src_h || !p->w || !p->h ||
       p->pitch<(unsigned)p->src_w*p->bpp)return 0;
    const unsigned row_bytes=(unsigned)p->src_w*p->bpp;
    /* First authenticate EVERY guest row. Failure must NEVER touch output. */
    for(unsigned sy=0;sy<p->src_h;sy++){
        if(!fetch(ctx,(uint64_t)p->source_guest+
                        (uint64_t)sy*p->pitch,row_bytes))return 0;
    }
    const unsigned x0=p->x,y0=p->y;
    const unsigned xend=x0+p->w>dw?dw:x0+p->w;
    const unsigned yend=y0+p->h>dh?dh:y0+p->h;
    for(unsigned y=0;y<dh;y++){
        volatile uint8_t *row=out+(uintptr_t)y*pitch;
        if(y<y0||y>=yend){
            for(unsigned j=0;j<dw*dstbytes;j++)row[j]=0u;
            continue;
        }
        for(unsigned j=0;j<x0*dstbytes;j++)row[j]=0u;
        for(unsigned j=xend*dstbytes;j<dw*dstbytes;j++)row[j]=0u;
        const unsigned sy=(y-y0)*(unsigned)p->src_h/p->h;
        const uint8_t *src=fetch(ctx,
            (uint64_t)p->source_guest+(uint64_t)sy*p->pitch,row_bytes);
        if(!src)return 0;
        for(unsigned x=x0;x<xend;x++){
            const unsigned sx=(x-x0)*(unsigned)p->src_w/p->w;
            uint8_t r,g,b;
            frf_p36_rgb(src+(uintptr_t)sx*p->bpp,
                p->fmt,p->pixel_order,p->layout,shadow,
                p->palette_offset,&r,&g,&b);
            const uintptr_t j=(uintptr_t)x*dstbytes;
            if(dstbytes==4u){
                if(!order){row[j]=b;row[j+1]=g;row[j+2]=r;}
                else {row[j]=r;row[j+1]=g;row[j+2]=b;}
                row[j+3]=0u;
            }else{
                const uint16_t pixel=!order?
                    (uint16_t)(((uint16_t)(r>>3u)<<11u)|
                        ((uint16_t)(g>>2u)<<5u)|(b>>3u)):
                    (uint16_t)(((uint16_t)(b>>3u)<<11u)|
                        ((uint16_t)(g>>2u)<<5u)|(r>>3u));
                row[j]=(uint8_t)pixel;
                row[j+1]=(uint8_t)(pixel>>8u);
            }
        }
    }
    return 1;
}
#endif
