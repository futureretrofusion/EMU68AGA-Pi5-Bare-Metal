/* P51: dirty rows for full-screen legacy P96 software scanout.
 * Hash source rows once; rebuild only affected output rows and cursor bands.
 * Periodic full repaint bounds any hash collision to 1s at 50 Hz.
 * All source rows authenticated before writing; no new MMIO or allocation.
 */
#ifndef FRF_PI5_P51_DIRTY_H
#define FRF_PI5_P51_DIRTY_H
#include "frf_pi5_p96_cursor_p39.h"
#define P51_SRC_H 1536u
#define P51_DST_H 2160u
#define P51_DST_W 4096u
typedef struct {
 frf_p36_plane_t old;
 unsigned valid,frames,ow,oh,opitch,obpp,oorder,old_y,old_h,palette;
 uint32_t previous[P51_SRC_H],current[P51_SRC_H];
 const uint8_t *rows[P51_SRC_H];
 uint16_t xmap[P51_DST_W];
 uint8_t dirty[P51_DST_H];
 /* Render whole output scanlines in private CPU memory before publishing.
  * The Pi5's one firmware framebuffer still lacks atomic vblank flipping;
  * this improves row coherence without inventing hardware sync. */
 uint32_t row_stage[P51_DST_W];
 unsigned rendered_rows;unsigned converted_rows;
} frf_p51_dirty_t;
static inline uint32_t frf_p51_hash(const uint8_t *p,unsigned n){
 uint32_t h=0x9e3779b9u;
#if defined(__aarch64__) && defined(__ARM_FEATURE_CRC32)
 while(n && ((uintptr_t)p&7u)){
  unsigned v=*p++;__asm__("crc32cb %w0,%w0,%w1":"+r"(h):"r"(v));--n;
 }
 while(n>=8u){
  uint64_t v;__builtin_memcpy(&v,p,8);
  __asm__("crc32cx %w0,%w0,%x1":"+r"(h):"r"(v));p+=8;n-=8;
 }
 while(n--){unsigned v=*p++;__asm__("crc32cb %w0,%w0,%w1":"+r"(h):"r"(v));}
#else
 while(n--)h=(h^*p++)*16777619u;
#endif
 return h;
}
static inline int frf_p51_same(const frf_p36_plane_t *a,const frf_p36_plane_t *b){
 return a->layout==b->layout && a->fmt==b->fmt && a->pixel_order==b->pixel_order &&
 a->bpp==b->bpp && a->x==b->x && a->y==b->y && a->w==b->w && a->h==b->h &&
 a->src_w==b->src_w && a->src_h==b->src_h && a->palette_offset==b->palette_offset &&
 a->source_guest==b->source_guest && a->pitch==b->pitch;
 /* List slot changes alone do not change a decoded pixel plane. */
}
static inline uint32_t frf_p51_palhash(const volatile uint8_t *shadow,unsigned base){
 uint32_t h=0x12345678u;
 for(unsigned i=0;i<256u;i++)h=(h^frf_p36_readle32(shadow,base+4u*i))*16777619u;
 return h;
}
static inline int frf_p51_band(unsigned y,unsigned top,unsigned h){return h&&y>=top&&y-top<h;}
static inline void frf_p51_store(volatile uint8_t *d,unsigned bpp,unsigned order,uint8_t r,uint8_t g,uint8_t b){
 if(bpp==4u){
    const uint32_t le=order?((uint32_t)r|((uint32_t)g<<8)|((uint32_t)b<<16)):
       ((uint32_t)b|((uint32_t)g<<8)|((uint32_t)r<<16));
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    *(volatile uint32_t*)d=__builtin_bswap32(le);
#else
    *(volatile uint32_t*)d=le;
#endif
 }else{
    const uint16_t le=order?((uint16_t)(b>>3)<<11)|((uint16_t)(g>>2)<<5)|(r>>3):
       ((uint16_t)(r>>3)<<11)|((uint16_t)(g>>2)<<5)|(b>>3);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    *(volatile uint16_t*)d=__builtin_bswap16(le);
#else
    *(volatile uint16_t*)d=le;
#endif
 }
}
static inline int frf_p51_render(frf_p51_dirty_t *s,const frf_p36_plane_t *p,
 const volatile uint8_t *shadow,frf_p36_fetch_row_fn fetch,void *ctx,
 volatile uint8_t *out,unsigned db,unsigned bytes,unsigned dw,unsigned dh,
 unsigned pitch,unsigned order,const frf_pi5_p96_cursor_p39_t *c){
 if(!s||!p||!shadow||!fetch||!out||!dw||!dh||dw>P51_DST_W||dh>P51_DST_H||
    !p->src_w||p->src_w>2048u||!p->src_h||p->src_h>P51_SRC_H||
    !p->bpp||p->bpp>4u||p->x||p->y||p->w!=dw||p->h!=dh||
    (db!=2u&&db!=4u)||order>1u||pitch<dw*db||
    (uintptr_t)out%db||pitch%db||(uint64_t)pitch*dh>bytes||
    p->pitch<(unsigned)p->src_w*p->bpp)return 0;
 if(p->fmt==13u&&(unsigned)p->palette_offset+1024u>FRF_P36_SHADOW_LEN)return 0;
 const unsigned rb=(unsigned)p->src_w*p->bpp;
 for(unsigned sy=0;sy<p->src_h;sy++){
    const uint8_t *r=fetch(ctx,(uint64_t)p->source_guest+(uint64_t)sy*p->pitch,rb);
    if(!r){s->valid=0;return 0;}
    s->rows[sy]=r;s->current[sy]=frf_p51_hash(r,rb);
 }
 const unsigned pal=p->fmt==13u?frf_p51_palhash(shadow,p->palette_offset):0u;
 const int geometry=!s->valid||!frf_p51_same(&s->old,p)||s->ow!=dw||s->oh!=dh||
   s->opitch!=pitch||s->obpp!=db||s->oorder!=order;
 const int full=geometry||s->palette!=pal||s->frames>=500u;
 if(geometry)for(unsigned x=0;x<dw;x++)s->xmap[x]=(uint16_t)(x*(unsigned)p->src_w/dw);
 s->rendered_rows=s->converted_rows=0;
 for(unsigned y=0;y<dh;y++){
    const unsigned sy=y*(unsigned)p->src_h/dh;
    const int redraw=full||s->previous[sy]!=s->current[sy]||
        frf_p51_band(y,s->old_y,s->old_h)||(c&&frf_p51_band(y,c->y,c->dst_h));
    s->dirty[y]=(uint8_t)!!redraw;
    if(!redraw)continue;
    ++s->rendered_rows;
    volatile uint8_t *d=out+(uintptr_t)y*pitch;
    /* Full-screen 1280x720 -> 1920x1080 duplicates some source rows.
     * Those rows are pixel-identical: copy the COMPLETE previous row
     * rather than converting it again. The previous row was redrawn
     * before any cursor was painted, so no cursor ghost is duplicated. */
    if(y && sy==(y-1u)*(unsigned)p->src_h/dh && s->dirty[y-1u]){
        __builtin_memcpy((void*)d,(const void*)
           (out+(uintptr_t)(y-1u)*pitch),dw*db);
        continue;
    }
    ++s->converted_rows;
    volatile uint8_t *stage=(volatile uint8_t *)s->row_stage;
    const uint8_t *src=s->rows[sy];
    for(unsigned x=0;x<dw;x++){
       uint8_t r,g,b;
       frf_p36_rgb(src+(uintptr_t)s->xmap[x]*p->bpp,p->fmt,p->pixel_order,p->layout,
         shadow,p->palette_offset,&r,&g,&b);
       frf_p51_store(stage+(uintptr_t)x*db,db,order,r,g,b);
    }
    __builtin_memcpy((void*)d,(const void *)s->row_stage,dw*db);
 }
 for(unsigned i=0;i<p->src_h;i++)s->previous[i]=s->current[i];
 s->old=*p;s->ow=dw;s->oh=dh;s->opitch=pitch;s->obpp=db;s->oorder=order;
 s->old_y=c?c->y:0u;s->old_h=c?c->dst_h:0u;s->palette=pal;
 s->valid=1u;s->frames=full?0u:s->frames+1u;
 if(c)(void)frf_pi5_p96_cursor_paint_p39(shadow,c,fetch,ctx,out,db,bytes,dw,dh,pitch,order);
 return 1;
}
#endif
