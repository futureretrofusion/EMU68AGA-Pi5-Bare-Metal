#include "stormaga_pi5_video_blit.h"
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
int main(void){
  const uint32_t w=1280,h=720,p16=2560,p32=5120;
  uint8_t *src=calloc(800u*286u,4);
  uint8_t *dst=calloc(h,p32);
  assert(src && dst);
  /* Source pixels already in the endian-independent ARGB memory layout. */
  src[0]=0xff;src[1]=0xff;src[2]=0;src[3]=0;
  src[4]=0xff;src[5]=0;src[6]=0xff;src[7]=0;
  assert(!stormaga_pi5_video_blit(dst,h*p32,p32,w,h,32,1,(uint32_t*)src));
  uint32_t top=(h-572u)/2u,left=(w-800u)/2u;
  uint8_t *px=dst+top*p32+left*4u;
  assert(px[0]==0 && px[1]==0 && px[2]==0xff && px[3]==0);
  assert(!memcmp(px,px+p32,8));
  assert(px[4]==0 && px[5]==0xff && px[6]==0 && px[7]==0);
  assert(!stormaga_pi5_video_blit(dst,h*p16,p16,w,h,16,1,(uint32_t*)src));
  px=dst+top*p16+left*2u;
  assert(px[0]==0 && px[1]==0xf8);
  assert(px[2]==0xe0 && px[3]==0x07);
  assert(!stormaga_pi5_video_blit(dst,h*p16,p16,w,h,16,0,(uint32_t*)src));
  px=dst+top*p16+left*2u;
  assert(px[0]==0x1f && px[1]==0);
  assert(stormaga_pi5_video_blit(dst,h*p16-1,p16,w,h,16,1,(uint32_t*)src)!=0);
  assert(stormaga_pi5_video_blit(dst,h*p16,p16,640,h,16,1,(uint32_t*)src)!=0);
  assert(stormaga_pi5_video_blit(dst,h*p16,p16,w,h,24,1,(uint32_t*)src)!=0);
  puts("PASS: full 800x286 AGA frame -> centered 1280x720 32/16-bit RGB/BGR duplicated rows, pitch/size guards");
  free(src);free(dst);
  return 0;
}
