#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include "frf_pi5_p64_rtg_async.h"
#define SW 1366u
#define SH 768u
#define DW 1920u
#define DH 1080u
#define BASE 0x30000000u
static uint8_t guest[SW*SH*4u+64u*64u+256u];
static uint8_t shadow[65536u];
static uint8_t *out,*reference;
static frf_p64_rtg_t async;
static frf_p51_dirty_t sync;
static unsigned flush_count,flush_bad;
static const uint8_t* fetch(void *ctx,uint64_t addr,unsigned size){
 (void)ctx;
 if(addr<BASE||addr-BASE+size>sizeof(guest))return NULL;
 return guest+addr-BASE;
}
static void flush(uintptr_t p,unsigned size){
 if(p<(uintptr_t)out||p+(uintptr_t)size>(uintptr_t)out+DW*DH*4u)
   ++flush_bad;
 ++flush_count;
}
static frf_p36_plane_t pl={
 .layout=4u,.fmt=7u,.pixel_order=0u,.bpp=4u,
 .src_w=SW,.src_h=SH,.w=DW,.h=DH,
 .source_guest=BASE,.pitch=SW*4u
};
static void writele32(unsigned off,uint32_t v){
 for(unsigned i=0;i<4;i++)shadow[off+i]=(uint8_t)(v>>(i*8u));
}
static void trial(const frf_pi5_p96_cursor_p39_t *cursor){
 int rc=frf_p51_render(&sync,&pl,shadow,fetch,NULL,reference,4u,
                   DW*DH*4u,DW,DH,DW*4u,0,cursor);
 assert(rc==1);
 if(!frf_p64_begin(&async,&pl,shadow,fetch,NULL,out,4u,
                   DW*DH*4u,DW,DH,DW*4u,0,cursor,flush)){
   fprintf(stderr,"cursor(%u,%u) size(%u,%u) source(%u,%u) pitch=%u, dh=%u dw=%u; refs %u,%u\n",
        cursor?cursor->x:0u,cursor?cursor->y:0u,
        cursor?cursor->dst_w:0u,cursor?cursor->dst_h:0u,
        cursor?cursor->src_w:0u,cursor?cursor->src_h:0u,
        cursor?cursor->pitch:0u, DH,DW, pl.src_w,pl.src_h);
   exit(5);
 }
 int n=0;
 do{
   rc=frf_p64_step(&async);
   assert(++n<25000);
   assert(rc>=0);
 }while(rc==0);
 assert(rc==1);
 if(memcmp(out,reference,DW*DH*4u)!=0){
   size_t x;
   for(x=0;x<DW*DH*4u;x++)if(out[x]!=reference[x])break;
   fprintf(stderr,"MISMATCH byte %zu, async=%02x ref=%02x, iterations %d\n",
    x,out[x],reference[x],n);
   abort();
 }
 assert(!flush_bad);
 printf("MATCH fmt=%u pixel-order=%u cursor=%u slices=%d dirty=%u flushed=%u\n",
   pl.fmt,pl.pixel_order,cursor!=NULL,n,async.changed_rows,flush_count);
}
int main(void){
 const size_t bytes=DW*DH*4u;
 out=calloc(1,bytes);reference=calloc(1,bytes);
 assert(out&&reference);
 for(size_t i=0;i<sizeof(guest);i++)guest[i]=(uint8_t)(i*73u+(i>>8));
 for(unsigned po=0;po<4;po++){
   pl.pixel_order=po;
   memset(out,0,bytes);memset(reference,0,bytes);
   memset(&sync,0,sizeof(sync));memset(&async,0,sizeof(async));
   trial(NULL);
 }
 pl.pixel_order=0;memset(&sync,0,sizeof(sync));memset(&async,0,sizeof(async));
 memset(out,0,bytes);memset(reference,0,bytes);trial(NULL);
 guest[(SH/2*SW+100)*4+2]^=0x20u;
 trial(NULL);
 trial(NULL);assert(async.changed_rows==0);
 frf_pi5_p96_cursor_p39_t cursor={
  .x=210u,.y=302u,.dst_w=32u,.dst_h=32u,.src_w=16u,.src_h=16u,
  .pitch=16u,.palette_offset=0x300u,.guest=BASE+SW*SH*4u
 };
 for(unsigned y=0;y<16;y++)for(unsigned x=0;x<16;x++)
   guest[SW*SH*4u+y*16u+x]=(uint8_t)((x+y)%4u);
 writele32(0x304u,0x00ff0000u);
 writele32(0x308u,0x0000ff00u);
 writele32(0x30cu,0x000000ffu);
 trial(&cursor);
 cursor.x+=75u;cursor.y+=55u;
 trial(&cursor);trial(NULL);
 /* P61/P62 clipped a pointer at the right/bottom edge; preserve exact
  * clipping and clear the old footprint on disappearance. */
 cursor.x=DW-5u;cursor.y=DH-3u;
 trial(&cursor);trial(NULL);
 guest[0]^=0xffu;trial(NULL);
 assert(async.committed_frames>=5u);
 puts("PASS P64 pixel-exact 1366x768->1920x1080 staged scanline conversion, four P96 pixel orders, 1-pixel change, moving/disappearing cursor.");
 free(out);free(reference);
}
