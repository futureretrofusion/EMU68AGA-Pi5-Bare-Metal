/* SPDX-License-Identifier: MPL-2.0
 * P69 snapshot: stage a complete RTG frame with source width and byte pitch.
 * Never use live palette or live guest rows during HDMI presentation.
 * A mismatched re-read marks the capture torn and prevents publication.
 */
#ifndef FRF_PI5_P69_CAPTURE_H
#define FRF_PI5_P69_CAPTURE_H
#include "frf_pi5_p69_present.h"
#include "frf_pi5_vc4shadow_p36.h"
typedef const uint8_t *(*frf_p69_fetch_fn)(void*,uint64_t,unsigned);
static inline int frf_p69_capture(frf_p69_frame_t *out,
 const frf_p36_plane_t *p,const volatile uint8_t *shadow,
 frf_p69_fetch_fn fetch,void *ctx,uint8_t *dest,unsigned capacity,
 unsigned verify) {
 if(!out||!p||!shadow||!fetch||!dest||!p->src_w||!p->src_h||
    p->src_w>FRF_P69_SOURCE_MAX_W||p->src_h>FRF_P69_SOURCE_MAX_H||
    !p->bpp||p->bpp>4u||p->pitch<(uint64_t)p->src_w*p->bpp||
    (uint64_t)p->src_w*p->src_h*p->bpp>capacity)return -1;
 if(!(p->fmt==13u&&p->bpp==1u)&&
    !(p->fmt==2u&&p->bpp==2u)&&
    !(p->fmt==4u&&p->bpp==2u)&&
    !(p->fmt==5u&&p->bpp==3u)&&
    !(p->fmt==7u&&p->bpp==4u))return -1;
 const unsigned rowbytes=p->src_w*p->bpp;
 const uint64_t source=p->source_guest;
 if((uint64_t)p->palette_offset+1024u>FRF_P36_SHADOW_LEN)return -1;
 for(unsigned i=0;i<256u;i++)
   out->palette[i]=p->fmt==13u?
     frf_p36_readle32(shadow,p->palette_offset+i*4u):0u;
 for(unsigned y=0;y<p->src_h;y++){
   const uint64_t guest=source+(uint64_t)y*p->pitch;
   if(guest<source)return -1;
   const uint8_t *row=fetch(ctx,guest,rowbytes);
   if(!row)return -1;
   __builtin_memcpy(dest+(uintptr_t)y*rowbytes,row,rowbytes);
 }
 if(verify){
   /* Re-read the same validated bytes, not stale unvalidated pointers.
    * Do not accept a frame with mixed row generations. */
   for(unsigned y=0;y<p->src_h;y++){
      const uint8_t *row=fetch(ctx,source+(uint64_t)y*p->pitch,rowbytes);
      if(!row)return -1;
      if(__builtin_memcmp(row,dest+(uintptr_t)y*rowbytes,rowbytes))return 1;
   }
   if(p->fmt==13u){
     for(unsigned i=0;i<256u;i++)
       if(out->palette[i]!=frf_p36_readle32(shadow,p->palette_offset+i*4u))
         return 1;
   }
 }
 out->pixels=dest;
 out->width=p->src_w;out->height=p->src_h;
 out->pitch=rowbytes;out->bpp=p->bpp;out->fmt=p->fmt;
 out->order=p->pixel_order;out->layout=p->layout;
 return 0;
}
#endif
