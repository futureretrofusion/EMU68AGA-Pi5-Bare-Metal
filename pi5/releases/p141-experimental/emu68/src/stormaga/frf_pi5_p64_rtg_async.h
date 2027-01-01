/* SPDX-License-Identifier: MPL-2.0
 * Pi5 P64: interruptible P96 renderer, single firmware framebuffer.
 * Unmodified P53/P62 CPU/JIT/USB/chipset code. CPU2 is sole scanout writer.
 *
 * Every slice is either <=4 source hashes, <=128 dirty classifications,
 * <=256 output pixels, a complete committed row + cache clean, or
 * <=1 cursor row. Never hold the 15600Hz AGA scheduler for a full frame.
 * Backend must check actual timer slack BEFORE invoking a slice.
 */
#ifndef FRF_PI5_P64_RTG_ASYNC_H
#define FRF_PI5_P64_RTG_ASYNC_H
#include "frf_pi5_p51_dirty.h"
#define FRF_P64_SCAN_BUDGET 4u
#define FRF_P64_X_BUDGET 512u
#define FRF_P64_META_BUDGET 128u
typedef void (*frf_p64_flush_fn)(uintptr_t,unsigned);
typedef struct {
 frf_p51_dirty_t cache;
 frf_p36_plane_t plane;
 frf_pi5_p96_cursor_p39_t cursor;
 frf_p36_fetch_row_fn fetch;
 void *ctx;
 const volatile uint8_t *shadow;
 volatile uint8_t *out;
 unsigned db,bytes,dw,dh,pitch,order,have_cursor;
 unsigned active,phase,scan_sy,scan_x,dirty_y,y,x,cursor_row,full,pal;
 unsigned centered,last_centered,cx,cy;
 unsigned last_src_sy;
 unsigned changed_rows,painted_rows,committed_frames,failed_frames;
 unsigned steps,max_step_kind;
 uint8_t source_stage[P51_SRC_H>0?8192u:1u];
 uint32_t presented_hash[P51_SRC_H];
 uint8_t source_painted[P51_SRC_H];
 frf_p64_flush_fn flush;
} frf_p64_rtg_t;
/* phase 0=idle,1=scan guest,2=map x,3=classify,4=draw,
 * 5=cursor,6=commit; 7=abort */
static inline void frf_p64_cancel(frf_p64_rtg_t *s) {
 if(!s)return;
 s->active=0u;s->phase=0u;s->cache.valid=0u;
 s->last_src_sy=UINT32_MAX;
}
static inline int frf_p64_begin(frf_p64_rtg_t *s,
 const frf_p36_plane_t *p,const volatile uint8_t *shadow,
 frf_p36_fetch_row_fn fetch,void *ctx,volatile uint8_t *out,
 unsigned db,unsigned bytes,unsigned dw,unsigned dh,unsigned pitch,
 unsigned order,const frf_pi5_p96_cursor_p39_t *cursor,
 frf_p64_flush_fn flush)
{
 if(!s||!p||!shadow||!fetch||!out||!flush||!dw||!dh||
    dw>P51_DST_W||dh>P51_DST_H ||
    !p->src_w||p->src_w>2048u||!p->src_h||p->src_h>P51_SRC_H ||
    !p->bpp||p->bpp>4u||p->x||p->y||p->w!=dw||p->h!=dh||
    (db!=2u&&db!=4u)||order>1u||pitch<dw*db||
    (uintptr_t)out%db||pitch%db||(uint64_t)pitch*dh>bytes||
    p->pitch<(unsigned)p->src_w*p->bpp ||
    (p->fmt==13u&&(unsigned)p->palette_offset+1024u>FRF_P36_SHADOW_LEN))
    return 0;
 if(cursor && (cursor->src_w>64u||cursor->src_h>64u||
      cursor->dst_w>256u||cursor->dst_h>256u||
      cursor->pitch<cursor->src_w||
      cursor->x>=dw||cursor->y>=dh))
    return 0;
 s->plane=*p;s->fetch=fetch;s->ctx=ctx;s->shadow=shadow;
 s->out=out;s->db=db;s->bytes=bytes;s->dw=dw;s->dh=dh;
 s->pitch=pitch;s->order=order;s->flush=flush;
 s->centered=0u;s->cx=s->cy=0u;
 s->have_cursor=cursor!=NULL;
 if(cursor)s->cursor=*cursor;
 s->active=1u;s->phase=1u;s->scan_sy=0u;
 s->scan_x=0u;s->dirty_y=0u;s->y=0u;s->x=0u;
 s->cursor_row=0u;s->last_src_sy=UINT32_MAX;
 s->changed_rows=0u;s->painted_rows=0u;
 s->steps=0u;s->max_step_kind=0u;
 for(unsigned i=0;i<p->src_h;i++)s->source_painted[i]=0u;
 return 1;
}
/* P67 optional 1:1 desktop centered in the existing scanout canvas.
 * Native AGA uses the original scaled path; no firmware modeset. */
static inline void frf_p67_center(frf_p64_rtg_t *s){
 if(s->plane.src_w<=s->dw&&s->plane.src_h<=s->dh){
  s->centered=1u;s->cx=(s->dw-s->plane.src_w)/2u;
  s->cy=(s->dh-s->plane.src_h)/2u;
 }
}
static inline int frf_p64_same_pending(const frf_p64_rtg_t *s,
 const frf_p36_plane_t *p){
 return s->active && frf_p51_same(&s->plane,p);
}
/* Decode format 7 (32-bit P96) exactly like frf_p36_rgb + frf_p51_store,
 * but use one 32-bit load/reorder/store rather than per-channel conversion.
 * word represents source bytes in big endian numerically on either host.
 */
static inline void frf_p64_pixel(volatile uint8_t *dst,const uint8_t *src,
 const frf_p36_plane_t *p,const volatile uint8_t *shadow,unsigned db,
 unsigned dest_order){
 if(p->fmt==7u&&p->bpp==4u&&db==4u){
    uint32_t w;
    __builtin_memcpy(&w,src,4u);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    w=__builtin_bswap32(w);
#endif
    const int src_a_rgb=(p->pixel_order==0u);
    const int src_a_bgr=(p->pixel_order==1u);
    const int src_rgb_a=((p->pixel_order==2u&&p->layout==4u)||
                          (p->pixel_order==3u&&p->layout==6u));
    uint32_t out;
    if(!dest_order){
       if(src_a_rgb)out=__builtin_bswap32(w)&0xffffff00u;
       else if(src_a_bgr)out=w<<8u;
       else if(src_rgb_a)out=__builtin_bswap32(w)<<8u;
       else out=w&0xffffff00u;
    }else{
       if(src_a_rgb)out=w<<8u;
       else if(src_a_bgr)out=__builtin_bswap32(w)&0xffffff00u;
       else if(src_rgb_a)out=w&0xffffff00u;
       else out=__builtin_bswap32(w)<<8u;
    }
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    out=__builtin_bswap32(out);
#endif
    *(volatile uint32_t *)dst=out;
 }else {
    uint8_t r,g,b;
    frf_p36_rgb(src,p->fmt,p->pixel_order,p->layout,shadow,p->palette_offset,
                &r,&g,&b);
    frf_p51_store(dst,db,dest_order,r,g,b);
 }
}
static inline int frf_p64_source_stage(frf_p64_rtg_t *s,unsigned sy){
 const unsigned rb=(unsigned)s->plane.src_w*s->plane.bpp;
 const uint8_t *row=s->fetch(s->ctx,
      (uint64_t)s->plane.source_guest+(uint64_t)sy*s->plane.pitch,rb);
 if(!row)return 0;
 __builtin_memcpy(s->source_stage,row,rb);
 s->presented_hash[sy]=frf_p51_hash(s->source_stage,rb);
 s->source_painted[sy]=1u;
 s->last_src_sy=sy;
 return 1;
}
/* Each call returns 0 while working, 1 on completed frame, -1 on failure. */
static inline int frf_p64_step(frf_p64_rtg_t *s){
 if(!s||!s->active)return -1;
 ++s->steps;
 const frf_p36_plane_t *p=&s->plane;
 frf_p51_dirty_t *c=&s->cache;
 if(s->phase==1u){
    const unsigned rb=p->src_w*p->bpp;
    for(unsigned i=0;i<FRF_P64_SCAN_BUDGET && s->scan_sy<p->src_h;i++){
       unsigned sy=s->scan_sy++;
       const uint8_t *r=s->fetch(s->ctx,
           (uint64_t)p->source_guest+(uint64_t)sy*p->pitch,rb);
       if(!r)goto bad;
       c->current[sy]=frf_p51_hash(r,rb);
    }
    if(s->scan_sy==p->src_h){
      s->pal=p->fmt==13u?frf_p51_palhash(s->shadow,p->palette_offset):0u;
      const int geometry=!c->valid||!frf_p51_same(&c->old,p)||
       c->ow!=s->dw||c->oh!=s->dh||c->opitch!=s->pitch||
       c->obpp!=s->db||c->oorder!=s->order||s->last_centered!=s->centered;
      s->full=geometry||c->palette!=s->pal||c->frames>=500u;
      s->phase=geometry&&!s->centered?2u:3u;
    }
    return 0;
 }
 if(s->phase==2u){
    unsigned stop=s->scan_x+FRF_P64_META_BUDGET;
    if(stop>s->dw)stop=s->dw;
    for(unsigned x=s->scan_x;x<stop;x++)
       c->xmap[x]=(uint16_t)((uint64_t)x*p->src_w/s->dw);
    s->scan_x=stop;
    if(stop==s->dw)s->phase=3u;
    return 0;
 }
 if(s->phase==3u){
    unsigned stop=s->dirty_y+FRF_P64_META_BUDGET;
    if(stop>s->dh)stop=s->dh;
    for(unsigned y=s->dirty_y;y<stop;y++){
       const unsigned inside=!s->centered||(y>=s->cy&&y-s->cy<p->src_h);
       unsigned sy=s->centered?(inside?y-s->cy:0u):(uint64_t)y*p->src_h/s->dh;
       const unsigned changed=s->full||(inside&&c->previous[sy]!=c->current[sy])||
          frf_p51_band(y,c->old_y,c->old_h)||
          (s->have_cursor&&frf_p51_band(y,s->cursor.y,s->cursor.dst_h));
       c->dirty[y]=(uint8_t)!!changed;
       if(changed)++s->changed_rows;
    }
    s->dirty_y=stop;
    if(stop==s->dh){
        s->phase=s->changed_rows?4u:6u;
        s->y=s->x=0u;
    }
    return 0;
 }
 if(s->phase==4u){
    if(s->y>=s->dh){
       s->phase=s->have_cursor?5u:6u;
       return 0;
    }
    const unsigned y=s->y;
    const unsigned inside=!s->centered||(y>=s->cy&&y-s->cy<p->src_h);
    const unsigned sy=s->centered?(inside?y-s->cy:0u):(uint64_t)y*p->src_h/s->dh;
    if(!c->dirty[y]){
       /* Scan at most 128 clean rows per iteration; do not waste
        * 1080 PAL scheduling opportunities on an idle desktop. */
       unsigned limit=y+128u;
       if(limit>s->dh)limit=s->dh;
       while(s->y<limit&&!c->dirty[s->y])s->y++;
       s->x=0u;
       return 0;
    }
    volatile uint8_t *dst=s->out+(uintptr_t)y*s->pitch;
    if(!inside){
        __builtin_memset((void*)dst,0,s->dw*s->db);
        s->flush((uintptr_t)dst,s->dw*s->db);
        s->painted_rows++;s->y++;s->x=0u;return 0;
    }
    /* Duplicated source row, already painted *without cursor*. */
    if(!s->centered&&s->x==0u&&y&&c->dirty[y-1u]&&
       sy==((uint64_t)(y-1u)*p->src_h/s->dh)){
        __builtin_memcpy((void*)dst,
              (const void*)(s->out+(uintptr_t)(y-1u)*s->pitch),
              s->dw*s->db);
        s->flush((uintptr_t)dst,s->dw*s->db);
        s->painted_rows++;
        s->y++;
        return 0;
    }
    volatile uint8_t *stage=(volatile uint8_t*)c->row_stage;
    const unsigned width=s->centered?p->src_w:s->dw;
    if(s->x==0u){
       if(!frf_p64_source_stage(s,sy))goto bad;
       if(s->centered){
          __builtin_memset((void*)stage,0,s->cx*s->db);
          __builtin_memset((void*)(stage+(uintptr_t)(s->cx+width)*s->db),
              0,(s->dw-s->cx-width)*s->db);
       }
    }
    unsigned end=s->x+FRF_P64_X_BUDGET;
    if(end>width)end=width;
    for(unsigned x=s->x;x<end;x++)
       frf_p64_pixel(stage+(uintptr_t)(x+s->cx)*s->db,
           s->source_stage+(uintptr_t)(s->centered?x:c->xmap[x])*p->bpp,p,s->shadow,
           s->db,s->order);
    s->x=end;
    if(s->x==width){
       /* Publish only a complete row, never partially converted pixels. */
       __builtin_memcpy((void*)dst,(const void*)c->row_stage,s->dw*s->db);
       s->flush((uintptr_t)dst,s->dw*s->db);
       s->painted_rows++;
       s->y++;
       s->x=0u;
    }
    return 0;
 }
 if(s->phase==5u){
    const frf_pi5_p96_cursor_p39_t *cursor=&s->cursor;
    if(s->cursor_row>=cursor->dst_h){s->phase=6u;return 0;}
    const unsigned y=cursor->y+s->cursor_row++;
    if(y>=s->dh)return 0; /* clipped cursor at bottom screen edge */
    const unsigned sy=(uint64_t)(y-cursor->y)*cursor->src_h/cursor->dst_h;
    const uint8_t *src=s->fetch(s->ctx,
                   (uint64_t)cursor->guest+(uint64_t)sy*cursor->pitch,
                   cursor->src_w);
    if(!src)goto bad;
    volatile uint8_t *dst=s->out+(uintptr_t)y*s->pitch;
    const unsigned xmax=(uint64_t)cursor->x+cursor->dst_w>s->dw?
                           s->dw:cursor->x+cursor->dst_w;
    for(unsigned x=cursor->x;x<xmax;x++){
      const unsigned sx=(uint64_t)(x-cursor->x)*cursor->src_w/cursor->dst_w;
      const unsigned color=src[sx];
      if(!color||color>=4u)continue;
      const uint32_t rgba=frf_p36_readle32(s->shadow,
                           cursor->palette_offset+color*4u);
      frf_p51_store(dst+(uintptr_t)x*s->db,s->db,s->order,
                   (uint8_t)(rgba>>16u),(uint8_t)(rgba>>8u),(uint8_t)rgba);
    }
    s->flush((uintptr_t)dst,s->dw*s->db);
    return 0;
 }
 if(s->phase==6u){
    for(unsigned sy=0;sy<p->src_h;sy++){
      if(s->source_painted[sy])c->previous[sy]=s->presented_hash[sy];
      /* Unchanged rows retain their old committed hash. */
    }
    c->old=*p;c->ow=s->dw;c->oh=s->dh;c->opitch=s->pitch;
    c->obpp=s->db;c->oorder=s->order;
    c->old_y=s->have_cursor?s->cursor.y:0u;
    c->old_h=s->have_cursor?s->cursor.dst_h:0u;
    s->last_centered=s->centered;
    c->palette=s->pal;c->valid=1u;c->frames=s->full?0u:c->frames+1u;
    ++s->committed_frames;
    s->active=0u;s->phase=0u;
    return 1;
 }
bad:
 s->cache.valid=0u;
 ++s->failed_frames;
 s->active=0u;s->phase=0u;
 return -1;
}
#endif
