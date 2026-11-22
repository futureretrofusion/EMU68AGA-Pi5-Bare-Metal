/* SPDX-License-Identifier: MIT
 * Pi 5 BE AGA -> LE mailbox framebuffer pixel contract.
 *
 * PHYSICAL HDMI v1.29 test proved R/B reversed; this version corrects output.
 * Amiga AGA framebuffer words: 0x00RRGGBB. Boot firmware framebuffer:
 * depth32 little-endian XRGB8888 with firmware pixel_order 1=RGB,
 * 0=BGR. AArch64 big-endian C MUST write the byte order explicitly.
 * This shared implementation is used by the runtime and tested.
 */
#ifndef PI5_FB_RGB_V131_H
#define PI5_FB_RGB_V131_H
#include <stdint.h>
static inline int pi5_fb_pack_v131(uint32_t argb,uint32_t depth,
                        uint32_t pixel_order,uint8_t out[4]){
 if(!out || (depth!=16u && depth!=32u) || pixel_order>1u)
     return -1;
 uint8_t r=(uint8_t)(argb>>16u),g=(uint8_t)(argb>>8u);
 uint8_t b=(uint8_t)argb;
 if(pixel_order==0u) {
    uint8_t x=r;r=b;b=x;
 }
 if(depth==32u){
    out[0]=r;out[1]=g;out[2]=b;out[3]=0u;
 } else {
    uint16_t c=(uint16_t)(((uint16_t)(b>>3u)<<11u)|
                           ((uint16_t)(g>>2u)<<5u)|(r>>3u));
    out[0]=(uint8_t)c;
    out[1]=(uint8_t)(c>>8u);
 }
 return (int)(depth/8u);
}
#endif
