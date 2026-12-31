/* SPDX-License-Identifier: MPL-2.0
 * P69 independent source-frame -> shared AGA-style HDMI presenter.
 * Pure freestanding arithmetic; host tests exercise every format.
 * Source frame is already captured into contiguous immutable memory.
 * One fast xmap and direct per-row scaling shared with native AGA.
 */
#ifndef FRF_PI5_P69_PRESENT_H
#define FRF_PI5_P69_PRESENT_H
#include <stdint.h>
#include <stddef.h>
#define FRF_P69_SOURCE_MAX_W 2048u
#define FRF_P69_SOURCE_MAX_H 1536u
#define FRF_P69_TARGET_MAX_W 4096u
#define FRF_P69_TARGET_MAX_H 2160u
#define FRF_P69_SOURCE_BYTES (FRF_P69_SOURCE_MAX_W*FRF_P69_SOURCE_MAX_H*4u)
#define FRF_P69_FMT_NATIVE 255u
typedef struct {
 const uint8_t *pixels;
 unsigned width,height,pitch,bpp,fmt,order,layout;
 uint32_t palette[256];
} frf_p69_frame_t;

static inline int frf_p69_valid(const frf_p69_frame_t *f,unsigned dw,unsigned dh,
 unsigned dp,unsigned db,unsigned out_bytes) {
 if(!f||!f->pixels||!f->width||!f->height||
    f->width>FRF_P69_SOURCE_MAX_W||f->height>FRF_P69_SOURCE_MAX_H||
    !dw||!dh||dw>FRF_P69_TARGET_MAX_W||dh>FRF_P69_TARGET_MAX_H||
    (db!=2u&&db!=4u)||dp<(uint64_t)dw*db||
    (uint64_t)dp*dh>out_bytes||
    f->pitch<(uint64_t)f->width*f->bpp||
    (uint64_t)f->pitch*f->height>FRF_P69_SOURCE_BYTES)
    return 0;
 return (f->fmt==FRF_P69_FMT_NATIVE&&f->bpp==4u)||
        (f->fmt==13u&&f->bpp==1u)||
        ((f->fmt==2u||f->fmt==4u)&&f->bpp==2u)||
        (f->fmt==5u&&f->bpp==3u)||
        (f->fmt==7u&&f->bpp==4u);
}
static inline void frf_p69_rgb(const frf_p69_frame_t *f,const uint8_t *p,
 uint8_t *r,uint8_t *g,uint8_t *b) {
 const unsigned fmt=f->fmt, order=f->order;
 if(fmt==FRF_P69_FMT_NATIVE) {
  *r=p[1];*g=p[2];*b=p[3];
 }else if(fmt==13u){
  const uint32_t c=f->palette[p[0]];
  *r=(uint8_t)(c>>16);*g=(uint8_t)(c>>8);*b=(uint8_t)c;
 }else if(fmt==2u||fmt==4u){
  const uint16_t v=(uint16_t)p[0]|((uint16_t)p[1]<<8);
  const unsigned vr=order==3u?v&31u:(v>>11)&31u;
  const unsigned vb=order==3u?(v>>11)&31u:v&31u;
  const unsigned vg=fmt==4u?(v>>5)&63u:(v>>5)&31u;
  *r=(uint8_t)((vr<<3)|(vr>>2));
  *g=fmt==4u?(uint8_t)((vg<<2)|(vg>>4)):(uint8_t)((vg<<3)|(vg>>2));
  *b=(uint8_t)((vb<<3)|(vb>>2));
 }else if(fmt==5u){
  *r=p[order==3u?0u:2u];*g=p[1];*b=p[order==3u?2u:0u];
 }else {
  if(order==0u){*r=p[1];*g=p[2];*b=p[3];}
  else if(order==1u){*r=p[3];*g=p[2];*b=p[1];}
  else if((order==2u&&f->layout==4u)||(order==3u&&f->layout==6u)){
   *r=p[0];*g=p[1];*b=p[2];
  }else{*r=p[2];*g=p[1];*b=p[0];}
 }
}
static inline void frf_p69_store(uint8_t *out,unsigned db,unsigned order,
 uint8_t r,uint8_t g,uint8_t b){
 if(db==4u){
  if(order==0u){out[0]=b;out[1]=g;out[2]=r;}
  else {out[0]=r;out[1]=g;out[2]=b;}
  out[3]=0u;
 }else{
  const uint16_t c=order==0u?
   (uint16_t)(((uint16_t)(r>>3)<<11)|((uint16_t)(g>>2)<<5)|(b>>3)):
   (uint16_t)(((uint16_t)(b>>3)<<11)|((uint16_t)(g>>2)<<5)|(r>>3));
  out[0]=(uint8_t)c;out[1]=(uint8_t)(c>>8u);
 }
}
static inline int frf_p69_render(const frf_p69_frame_t *f,uint8_t *out,
 unsigned dw,unsigned dh,unsigned dp,unsigned db,unsigned order,
 unsigned out_bytes){
 if(!out||order>1u||!frf_p69_valid(f,dw,dh,dp,db,out_bytes))return -1;
 uint16_t xmap[FRF_P69_TARGET_MAX_W];
 for(unsigned x=0;x<dw;x++)xmap[x]=(uint16_t)((uint64_t)x*f->width/dw);
 /* Every HDMI row is built from the *same immutable captured frame*.
  * P69 never re-reads live guest pixels while presenting. */
 for(unsigned y=0;y<dh;y++){
  const unsigned sy=(uint32_t)((uint64_t)y*f->height/dh);
  const uint8_t *src=f->pixels+(uintptr_t)sy*f->pitch;
  uint8_t *row=out+(uintptr_t)y*dp;
  for(unsigned x=0;x<dw;x++){
   const uint8_t *pix=src+(uintptr_t)xmap[x]*f->bpp;
   uint8_t r,g,b;frf_p69_rgb(f,pix,&r,&g,&b);
   frf_p69_store(row+(uintptr_t)x*db,db,order,r,g,b);
  }
 }
 return 0;
}
#endif
