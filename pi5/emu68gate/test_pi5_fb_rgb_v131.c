/* v131 hardware-photo verified RGB red/blue correction AGA RGB through BE->LE firmware scanout. */
#include "pi5_fb_rgb_v131.h"
#include <stdint.h>
#include <stdio.h>
static int errors,tests;
#define CK(x) do {tests++;if(!(x)){errors++;printf("FAIL line %d %s\n",__LINE__,#x);}}while(0)
static void run(uint32_t rgb,uint32_t order,uint8_t a,uint8_t b,uint8_t c){
 uint8_t p[4]={0x77,0x77,0x77,0x77};
 CK(pi5_fb_pack_v131(rgb,32u,order,p)==4);
 CK(p[0]==a && p[1]==b && p[2]==c && p[3]==0u);
}
int main(void){
 uint8_t p[4]={0};
 run(0x00ee4444u,1u,0xeeu,0x44u,0x44u); /* red Amiga cursor */
 run(0x00ee4444u,0u,0x44u,0x44u,0xeeu);
 run(0x0000ff00u,1u,0u,255u,0u);
 run(0x000000ffu,1u,0u,0u,255u);

 run(0x00ff0000u,1u,255u,0,0); /* physical red swatch MUST render red */
 run(0x0000ff00u,1u,0,255u,0);  /* green channel retained */
 run(0x000000ffu,1u,0,0,255u);  /* physical blue swatch MUST render blue */
 run(0x00ccccccu,1u,0xccu,0xccu,0xccu);
 run(0x00eeecccu,1u,0xeeu,0xecu,0xccu);
 run(0x00000000u,1u,0u,0u,0u);
 run(0x00ffffffu,1u,0xffu,0xffu,0xffu);
 CK(pi5_fb_pack_v131(0x00ff0000u,16u,1u,p)==2);
 CK(p[0]==0x1fu && p[1]==0u);
 CK(pi5_fb_pack_v131(0x000000ffu,16u,1u,p)==2);
 CK(p[0]==0u && p[1]==0xf8u);
 CK(pi5_fb_pack_v131(0x00ff0000u,16u,0u,p)==2);
 CK(p[0]==0u && p[1]==0xf8u);
 CK(pi5_fb_pack_v131(0x00ee4444u,15u,1u,p)<0);
 CK(pi5_fb_pack_v131(0x00ee4444u,32u,2u,p)<0);
 CK(pi5_fb_pack_v131(0x00ee4444u,32u,1u,0)<0);
 printf("Pi5 v129 BE AGA RGB -> LE framebuffer: %d PASS / %d FAIL\n",tests-errors,errors);
 return errors!=0;
}
