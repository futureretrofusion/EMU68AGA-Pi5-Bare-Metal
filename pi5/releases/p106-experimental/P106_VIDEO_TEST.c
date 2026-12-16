#include <stdint.h>
#include <stdlib.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stormaga_pi5_video_blit.h>
extern volatile uint32_t p93_agaboot_commands;
#define AGAW 800u
#define AGAH 286u
#define VC5W 720u
#define VC5H 576u
#define LOGW 1280u
#define LOGH 720u
static unsigned measure(const uint8_t *img,uint32_t w,uint32_t h,
 unsigned *xmin,unsigned *ymin,unsigned *xmax,unsigned *ymax){
 unsigned minx=w,miny=h,maxx=0,maxy=0,found=0;
 for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
    unsigned pos=(y*w+x)*2;
    if(img[pos]||img[pos+1]){
      found++;if(x<minx)minx=x;if(y<miny)miny=y;
      if(x>maxx)maxx=x;if(y>maxy)maxy=y;
    }
 }
 *xmin=minx;*ymin=miny;*xmax=maxx;*ymax=maxy;
 return found;
}
int main(void){
 uint32_t *src=malloc(AGAW*AGAH*4);
 uint8_t *a=malloc(VC5W*VC5H*2),*b=malloc(VC5W*VC5H*2);
 assert(src&&a&&b);
 for(unsigned i=0;i<AGAW*AGAH;i++)src[i]=0x80808000u;
 /* Original Pi4 default scale=0: custom VC5 720x576 RGB565
  * stretches to 1280x720 through HVS; software precompensates. */
 assert(stormaga_pi5_video_blit_calibrated(a,VC5W*VC5H*2,VC5W*2,VC5W,VC5H,
          16u,0u,src,LOGW,LOGH)==0);
 unsigned x0,y0,x1,y1;
 unsigned pixels=measure(a,VC5W,VC5H,&x0,&y0,&x1,&y1);
 double physical_aspect=(double)(x1-x0+1)*LOGW/VC5W/
                        ((double)(y1-y0+1)*LOGH/VC5H);
 printf("P106 default 4:3 native VC5 content x=%u..%u y=%u..%u pix=%u physical ratio=%0.5f\n",
         x0,x1,y0,y1,pixels,physical_aspect);
 assert(x0>40 && x0<100);
 assert(x1<VC5W-30 && y0==0 && y1==VC5H-1);
 assert(physical_aspect>1.42 && physical_aspect<1.49);
 /* Pi4 AGAStorm 1.125 16:9 should now be accepted (old P93 rejected). */
 assert(stormaga_pi5_agaboot_write(0x5974u)==1);
 assert(stormaga_pi5_video_blit_calibrated(b,VC5W*VC5H*2,VC5W*2,VC5W,VC5H,
          16u,0u,src,LOGW,LOGH)==0);
 unsigned xx0,yy0,xx1,yy1;
 (void)measure(b,VC5W,VC5H,&xx0,&yy0,&xx1,&yy1);
 double widescreen=(double)(xx1-xx0+1)*LOGW/VC5W/
                  ((double)(yy1-yy0+1)*LOGH/VC5H);
 printf("P106 16:9 mode physical ratio=%0.4f, cmdcount=%u\n",
        widescreen,(unsigned)p93_agaboot_commands);
 assert(widescreen>1.73 && widescreen<1.82);
 assert(memcmp(a,b,VC5W*VC5H*2)!=0);
 /* P93 in AGABoot: modes 0-7 all count now. */
 for(unsigned mode=0;mode<8;mode++)
     assert(stormaga_pi5_agaboot_write((uint16_t)(0x5970u|mode))==1);
 assert(stormaga_pi5_agaboot_write(0x5970u));
 assert(stormaga_pi5_agaboot_write(0x5984u));
 assert(stormaga_pi5_video_blit_calibrated(b,VC5W*VC5H*2,VC5W*2,VC5W,VC5H,
          16u,0u,src,LOGW,LOGH)==0);
 assert(memcmp(a,b,VC5W*VC5H*2)!=0);
 /* CPU3 native same-shape path has no extra calibration. */
 uint8_t *large=malloc(LOGW*LOGH*2);
 assert(large);
 assert(stormaga_pi5_video_blit(large,LOGW*LOGH*2,LOGW*2,LOGW,LOGH,16u,0u,src)==0);
 puts("P106 PASS default aspect, VC5 physical correction, 1.125 scale modes, scanlines, P69 native path");
 free(large);free(b);free(a);free(src);return 0;
}
