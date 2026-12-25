/* SPDX-License-Identifier: MPL-2.0
 * Cursor-free background + independent single-writer software cursor.
 * All structures and callbacks owned by CPU2. No hardware modeset. */
#ifndef FRF_PI5_P68_CURSOR_H
#define FRF_PI5_P68_CURSOR_H
#include "frf_pi5_p64_rtg_async.h"
typedef struct {
 frf_pi5_p96_cursor_p39_t c;
 unsigned valid;
 uint32_t palette[4];
 uint8_t image[64u*64u];
} frf_p68_pointer_t;
typedef struct {
 frf_p68_pointer_t painted,target,latest;
 unsigned phase,row,latest_gen,target_gen,painted_gen;
} frf_p68_cursor_state_t;
static inline int frf_p68_pointer_eq(const frf_p68_pointer_t *a,const frf_p68_pointer_t *b){
 if(a->valid!=b->valid)return 0;
 if(!a->valid)return 1;
 return a->c.x==b->c.x&&a->c.y==b->c.y&&a->c.dst_w==b->c.dst_w&&a->c.dst_h==b->c.dst_h&&
        a->c.src_w==b->c.src_w&&a->c.src_h==b->c.src_h&&
        !__builtin_memcmp(a->palette,b->palette,sizeof(a->palette))&&
        !__builtin_memcmp(a->image,b->image,sizeof(a->image));
}
static inline int frf_p68_capture(frf_p68_pointer_t *p,const frf_pi5_p96_cursor_p39_t *c,
 const volatile uint8_t *shadow,frf_p36_fetch_row_fn fetch,void *ctx){
 p->valid=0u;
 if(!c)return 1;
 if(!c->src_w||!c->src_h||c->src_w>64u||c->src_h>64u||
    !c->dst_w||!c->dst_h||c->dst_w>256u||c->dst_h>256u||
    c->pitch<c->src_w||c->palette_offset>FRF_P36_SHADOW_LEN-16u)return 0;
 p->c=*c;
 __builtin_memset(p->image,0,sizeof(p->image));
 for(unsigned y=0;y<c->src_h;y++){
    const uint8_t *r=fetch(ctx,(uint64_t)c->guest+(uint64_t)y*c->pitch,c->src_w);
    if(!r)return 0;
    __builtin_memcpy(p->image+y*64u,r,c->src_w);
 }
 for(unsigned i=0;i<4u;i++)p->palette[i]=frf_p36_readle32(shadow,c->palette_offset+i*4u);
 p->valid=1u;return 1;
}
static inline void frf_p68_overlay_row(const frf_p68_pointer_t *p,volatile uint8_t *row,
 unsigned y,unsigned w,unsigned bpp,unsigned order){
 if(!p->valid||y<p->c.y||y-p->c.y>=p->c.dst_h||p->c.x>=w)return;
 unsigned sy=(uint64_t)(y-p->c.y)*p->c.src_h/p->c.dst_h;
 unsigned end=p->c.dst_w>w-p->c.x?w-p->c.x:p->c.dst_w;
 for(unsigned x=0;x<end;x++){
   unsigned sx=(uint64_t)x*p->c.src_w/p->c.dst_w;
   unsigned color=p->image[sy*64u+sx];
   if(!color||color>=4u)continue;
   uint32_t v=p->palette[color];
   frf_p51_store(row+(uintptr_t)(p->c.x+x)*bpp,bpp,order,(uint8_t)(v>>16u),(uint8_t)(v>>8u),(uint8_t)v);
 }
}
static inline void frf_p68_publish(frf_p68_cursor_state_t *s,const frf_p68_pointer_t *p){
 if(!frf_p68_pointer_eq(&s->latest,p)){s->latest=*p;++s->latest_gen;}
}
static inline unsigned frf_p68_pending(const frf_p68_cursor_state_t *s){
 return s->phase||s->painted_gen!=s->latest_gen;
}
static inline void frf_p68_reset(frf_p68_cursor_state_t *s){
 s->phase=s->row=0u;s->painted.valid=s->target.valid=s->latest.valid=0u;
 s->latest_gen=s->target_gen=s->painted_gen=0u;
}
/* Restore the whole old cursor rectangle before drawing the target.
 * Each step copies one clipped row of at most 256 pixels; the bulk
 * renderer is paused until the transaction completes. */
static inline void frf_p68_step(frf_p68_cursor_state_t *s,const uint8_t *clean,
 volatile uint8_t *out,unsigned w,unsigned h,unsigned pitch,unsigned bpp,unsigned order,
 frf_p64_flush_fn flush){
 if(!s->phase){
   if(s->painted_gen==s->latest_gen)return;
   s->target=s->latest;s->target_gen=s->latest_gen;s->phase=1u;s->row=0u;
 }
 const frf_p68_pointer_t *p=s->phase==1u?&s->painted:&s->target;
 if(!p->valid||s->row>=p->c.dst_h||p->c.y>=h||s->row>=h-p->c.y||p->c.x>=w){
    if(s->phase==1u){s->phase=2u;s->row=0u;}
    else{s->painted=s->target;s->painted_gen=s->target_gen;s->phase=0u;s->row=0u;}
    return;
 }
 unsigned y=p->c.y+s->row++;
 unsigned n=p->c.dst_w>w-p->c.x?w-p->c.x:p->c.dst_w;
 volatile uint8_t *r=out+(uintptr_t)y*pitch;
 uintptr_t off=(uintptr_t)y*pitch+(uintptr_t)p->c.x*bpp;
 __builtin_memcpy((void*)(out+off),clean+off,n*bpp);
 if(s->phase==2u)frf_p68_overlay_row(p,r,y,w,bpp,order);
 flush((uintptr_t)(out+off),n*bpp);
}
#endif
