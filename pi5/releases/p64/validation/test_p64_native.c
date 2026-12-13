#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "frf_pi5_p64_rtg_async.h"
#include "stormaga_pi5_video_blit.h"
#define SW 800u
#define SH 286u
#define DW 1920u
#define DH 1080u
#define BASE 0x10000000u
static uint32_t fb[SW*SH];
static uint8_t *async_out,*reference_out;
static uint8_t zero_shadow[1024];
static frf_p64_rtg_t renderer;
static frf_p36_plane_t p={
 .layout=4u,.fmt=7u,.pixel_order=0u,.bpp=4u,
 .src_w=SW,.src_h=SH,.w=DW,.h=DH,
 .source_guest=BASE,.pitch=SW*4u
};
static const uint8_t *fetch(void *ctx,uint64_t guest,unsigned n){
 if(guest<BASE||guest-BASE+n>SW*SH*4u)return NULL;
 return (const uint8_t*)ctx+guest-BASE;
}
static void flush(uintptr_t a,unsigned n){
 assert(a>=(uintptr_t)async_out);
 assert(a+n<=(uintptr_t)async_out+DW*DH*4u);
}
static void pass(void){
 assert(frf_p64_begin(&renderer,&p,zero_shadow,fetch,fb,
      async_out,4,DW*DH*4,DW,DH,DW*4,0,NULL,flush));
 int r=0;
 for(int i=0;i<18000;i++){
   r=frf_p64_step(&renderer);
   assert(r>=0);
   if(r==1)break;
 }
 assert(r==1);
 assert(!stormaga_pi5_video_blit(reference_out,DW*DH*4,DW*4,DW,DH,32,0,fb));
 if(memcmp(async_out,reference_out,DW*DH*4)){
   unsigned i=0;while(i<DW*DH*4&&async_out[i]==reference_out[i])++i;
   fprintf(stderr,"P64 native mismatch byte %u: %x/%x\n",i,async_out[i],reference_out[i]);
   exit(1);
 }
}
int main(void){
 async_out=calloc(1,DW*DH*4);reference_out=calloc(1,DW*DH*4);
 assert(async_out&&reference_out);
 for(unsigned i=0;i<SW*SH;i++)fb[i]=(uint32_t)(i*0x01093u)^0xa036ff20u;
 pass();
 pass();assert(renderer.changed_rows==0);
 fb[107u*SW+415u]^=0x00010100u;
 pass();assert(renderer.changed_rows>=3);
 puts("PASS P64 NATIVE 800x286 -> 1920x1080 async pixel-exact vs original P62 AGABOOT blender; static and changed scanline.");
}
