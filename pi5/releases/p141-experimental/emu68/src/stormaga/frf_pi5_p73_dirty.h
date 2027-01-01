/* SPDX-License-Identifier: MPL-2.0
 * P73 RTG source-row damage cache. Freestanding, host-tested.
 * Keep P69's private packed source snapshot and cursor-FREE output stage.
 * Only rows that changed are converted and published to the HDMI buffer.
 */
#ifndef FRF_PI5_P73_DIRTY_H
#define FRF_PI5_P73_DIRTY_H
#include "frf_pi5_p69_present.h"
#include "frf_pi5_p51_dirty.h"
typedef struct {
  frf_p36_plane_t plane;
  unsigned valid, dw, dh, dp, db, order;
  uint32_t hashes[FRF_P69_SOURCE_MAX_H];
  uint8_t source_valid[FRF_P69_SOURCE_MAX_H];
  uint8_t source_dirty[FRF_P69_SOURCE_MAX_H];
  uint8_t dst_dirty[FRF_P69_TARGET_MAX_H];
  uint16_t xmap[FRF_P69_TARGET_MAX_W];
  uint16_t ymap[FRF_P69_TARGET_MAX_H];
  uint32_t palette[256];
  unsigned dirty_src,dirty_dst,frame_seq,full_frames;
} frf_p73_dirty_t;
static inline void frf_p73_reset(frf_p73_dirty_t *d) {
  if(!d)return;
  d->valid=0u;
  d->dirty_src=d->dirty_dst=0u;
}
static inline int frf_p73_plan(frf_p73_dirty_t *d,const frf_p69_frame_t *f,
 const frf_p36_plane_t *p,
 unsigned dw,unsigned dh,unsigned dp,unsigned db,unsigned order,
 unsigned stagebytes) {
 if(!d||!p||!frf_p69_valid(f,dw,dh,dp,db,stagebytes)||order>1u)return -1;
 unsigned full=!d->valid||!frf_p51_same(&d->plane,p)||
               d->dw!=dw||d->dh!=dh||d->dp!=dp||
               d->db!=db||d->order!=order;
 if(!full&&f->fmt==13u &&
    __builtin_memcmp(d->palette,f->palette,sizeof(f->palette)))
   full=1u;
 if(full){
   for(unsigned x=0;x<dw;x++)
     d->xmap[x]=(uint16_t)((uint64_t)x*f->width/dw);
   for(unsigned y=0;y<dh;y++)
     d->ymap[y]=(uint16_t)((uint64_t)y*f->height/dh);
   __builtin_memset(d->source_valid,0,sizeof(d->source_valid));
   ++d->full_frames;
 }
 d->dirty_src=0u;
 for(unsigned sy=0;sy<f->height;sy++){
   const uint8_t *src=f->pixels+(uintptr_t)sy*f->pitch;
   const unsigned len=f->width*f->bpp;
   const uint32_t hash=frf_p51_hash(src,len);
   const unsigned dirty=full||!d->source_valid[sy]||d->hashes[sy]!=hash;
   d->source_dirty[sy]=(uint8_t)dirty;
   d->source_valid[sy]=1u;
   d->hashes[sy]=hash;
   d->dirty_src+=dirty;
 }
 d->dirty_dst=0u;
 for(unsigned y=0;y<dh;y++){
   unsigned dirty=d->source_dirty[d->ymap[y]]!=0u;
   d->dst_dirty[y]=(uint8_t)dirty;
   d->dirty_dst+=dirty;
 }
 d->plane=*p;d->dw=dw;d->dh=dh;d->dp=dp;d->db=db;d->order=order;
 if(f->fmt==13u)__builtin_memcpy(d->palette,f->palette,sizeof(f->palette));
 d->valid=1u;
 ++d->frame_seq;
 return (int)d->dirty_dst;
}
static inline int frf_p73_render_changed(frf_p73_dirty_t *d,
 const frf_p69_frame_t *f,uint8_t *stage,unsigned stagebytes){
 if(!d||!d->valid||!stage||
    !frf_p69_valid(f,d->dw,d->dh,d->dp,d->db,stagebytes))return -1;
 const unsigned rowbytes=d->dw*d->db;
 for(unsigned y=0;y<d->dh;y++){
   if(!d->dst_dirty[y])continue;
   uint8_t *out=stage+(uintptr_t)y*d->dp;
   if(y&&d->dst_dirty[y-1u]&&d->ymap[y-1u]==d->ymap[y]){
     __builtin_memcpy(out,out-d->dp,rowbytes);
     continue;
   }
   const uint8_t *src=f->pixels+(uintptr_t)d->ymap[y]*f->pitch;
   for(unsigned x=0;x<d->dw;x++){
     const uint8_t *pix=src+(uintptr_t)d->xmap[x]*f->bpp;
     uint8_t r,g,b;
     frf_p69_rgb(f,pix,&r,&g,&b);
     frf_p69_store(out+(uintptr_t)x*d->db,d->db,d->order,r,g,b);
   }
 }
 return (int)d->dirty_dst;
}
#endif
