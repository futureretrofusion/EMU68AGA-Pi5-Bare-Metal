#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "frf_pi5_p64_rtg_async.h"
#define SW 640u
#define SH 400u
#define DW 1920u
#define DH 1080u
#define BASE 0x30000000u
static uint8_t guest[SW*SH*4u],shadow[65536u],*out,*gold;
static frf_p64_rtg_t s;
static frf_p51_dirty_t reference;
static const uint8_t *fetch(void *ctx,uint64_t addr,unsigned n){
 (void)ctx;
 if(addr<BASE ||addr-BASE+n>sizeof(guest))return NULL;
 return guest+addr-BASE;
}
static void flush(uintptr_t a,unsigned n){
 assert(a>=(uintptr_t)out);
 assert(a+n<=(uintptr_t)out+DW*DH*4u);
}
static frf_p36_plane_t p={
 .layout=4u,.fmt=13u,.pixel_order=0u,.bpp=1u,.src_w=SW,.src_h=SH,
 .pitch=SW,.w=DW,.h=DH,.source_guest=BASE,.palette_offset=0x300u
};
static void setup_palette(void){
 for(unsigned i=0;i<256u;i++){
  uint32_t v=(i<<16u)|((255u-i)<<8u)|((i*3u)&255u);
  for(unsigned j=0;j<4u;j++)shadow[p.palette_offset+i*4u+j]=(uint8_t)(v>>(j*8u));
 }
}
static void pass(void){
 assert(frf_p64_begin(&s,&p,shadow,fetch,NULL,out,4u,
                      DW*DH*4u,DW,DH,DW*4u,0,NULL,flush));
 for(unsigned i=0;i<50000u;i++){
   int r=frf_p64_step(&s);
   assert(r>=0);
   if(r==1)return;
 }
 assert(!"timeout");
}
static void verify(void){
 assert(frf_p51_render(&reference,&p,shadow,fetch,NULL,gold,
                       4u,DW*DH*4u,DW,DH,DW*4u,0,NULL));
 assert(!memcmp(out,gold,DW*DH*4u));
}
int main(void){
 out=calloc(1,DW*DH*4u);gold=calloc(1,DW*DH*4u);assert(out&&gold);
 for(unsigned i=0;i<SW*SH;i++)guest[i]=(uint8_t)(i*19u+(i>>8));
 setup_palette();
 pass();verify();
 unsigned before=s.committed_frames;
 assert(frf_p64_begin(&s,&p,shadow,fetch,NULL,out,4u,
                    DW*DH*4u,DW,DH,DW*4u,0,NULL,flush));
 for(unsigned i=0;i<90;i++)assert(frf_p64_step(&s)==0);
 assert(s.active);
 frf_p64_cancel(&s);assert(!s.active);
 guest[(SH/2u)*SW+110u]^=0x30u;
 pass();verify();
 assert(s.committed_frames==before+1);
 shadow[p.palette_offset+1u*4u+2u]^=0x40u;
 pass();verify();
 puts("PASS P64 palette-indexed pixel conversion, 90-step mid-frame cancellation, reinitialisation and palette invalidation");
}
