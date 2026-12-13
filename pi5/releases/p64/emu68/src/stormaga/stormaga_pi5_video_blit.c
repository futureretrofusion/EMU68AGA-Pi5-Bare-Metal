/* SPDX-License-Identifier: MIT
 * P32 Pi5 AGA scanout - AGABOOT RTG Image SCALE INTEGER default.
 *
 * Match the Pi4 aga_hvs.c scale_mode=1, fit() algorithm for PAL:
 *   sw = crop_w * 520, sh = crop_h * 1000;
 *   first fit into HDMI visible area, then round the destination height
 *   DOWN to a whole multiple of Amiga source lines and recompute width
 *   from PAL aspect. Centre the result and black the surrounding borders.
 *
 * Default AGABOOT zoom crop=whole overscan 800x286, scale=integer.
 * Firmware CEA VIC19 remains 1280x720p50, independent of crop. RGB/BGR
 * mailbox order 0=BGR, 1=RGB retained. No guest CPU/audio/IRQ changes.
 */
#include <stdint.h>
#include <stddef.h>
#include "stormaga_pi5_video_blit.h"
#define AGA_W 800u
#define AGA_H 286u
#define MAX_W 4096u
typedef struct {
    uint32_t x,y,w,h;
} frf_integer_fit_t;
static __attribute__((unused)) frf_integer_fit_t frf_agaboot_integer_fit_p32(uint32_t display_w,uint32_t display_h) {
    const uint64_t sw=(uint64_t)AGA_W*520u;
    const uint64_t sh=(uint64_t)AGA_H*1000u;
    uint32_t target_w,target_h;
    if((uint64_t)display_w*sh <= (uint64_t)display_h*sw) {
        target_w=display_w;
        target_h=(uint32_t)((uint64_t)display_w*sh/sw);
    } else {
        target_h=display_h;
        target_w=(uint32_t)((uint64_t)display_h*sw/sh);
    }
    if(target_h>=AGA_H) {
        target_h=(target_h/AGA_H)*AGA_H;
        target_w=(uint32_t)((uint64_t)target_h*sw/sh);
    }
    if(target_w>display_w)target_w=display_w;
    if(target_h>display_h)target_h=display_h;
    if(!target_w)target_w=1;
    if(!target_h)target_h=1;
    return (frf_integer_fit_t){
        .x=(display_w-target_w)/2u,
        .y=(display_h-target_h)/2u,
        .w=target_w,.h=target_h
    };
}

int stormaga_pi5_video_blit(volatile void *dst,uint32_t dst_bytes,
    uint32_t pitch,uint32_t width,uint32_t height,
    uint32_t depth,uint32_t order,const uint32_t *argb)
{
    if(!dst||!argb||(depth!=16u&&depth!=32u)||
       (order!=0u&&order!=1u)||
       width<AGA_W||height<AGA_H*2u||
       width>MAX_W||height>2160u)return -1;
    const uint32_t bpp=depth/8u;
    if(pitch<width*bpp || pitch%bpp ||
       (uint64_t)pitch*height>dst_bytes)return -2;
    frf_integer_fit_t dstrect={0u,0u,width,height}; /* P49 full-screen fill */
    uint16_t xmap[MAX_W];
    for(uint32_t x=0;x<dstrect.w;x++)
        xmap[x]=(uint16_t)((uint64_t)x*AGA_W/dstrect.w);
    volatile uint8_t *out=(volatile uint8_t*)dst;
    const volatile uint8_t *src=(const volatile uint8_t*)(const void*)argb;
    for(uint32_t y=0;y<height;y++) {
        volatile uint8_t *row=out+(uintptr_t)y*pitch;
        if(y<dstrect.y||y>=dstrect.y+dstrect.h) {
            for(uint32_t x=0;x<width*bpp;x++)row[x]=0;
            continue;
        }
        /* Side borders must be cleared every frame, not just during POST.
         * This avoids leftover Workbench UI on zoom/scaling transitions. */
        for(uint32_t x=0;x<dstrect.x*bpp;x++)row[x]=0;
        for(uint32_t x=(dstrect.x+dstrect.w)*bpp;x<width*bpp;x++)row[x]=0;
        const uint32_t sy=(uint32_t)((uint64_t)(y-dstrect.y)*AGA_H/dstrect.h);
        const volatile uint8_t *line=src+(uintptr_t)sy*AGA_W*4u;
        for(uint32_t x=0;x<dstrect.w;x++) {
            const uintptr_t i=(uintptr_t)xmap[x]*4u;
            const uintptr_t j=(uintptr_t)(dstrect.x+x)*bpp;
            const uint8_t r=line[i+1],g=line[i+2],b=line[i+3];
            if(depth==32u) {
                if(order==0u){row[j]=b;row[j+1]=g;row[j+2]=r;}
                else {row[j]=r;row[j+1]=g;row[j+2]=b;}
                row[j+3]=0u;
            } else {
                const uint16_t v=order==0u ?
                    (uint16_t)(((uint16_t)(r>>3)<<11)|
                     ((uint16_t)(g>>2)<<5)|(b>>3)) :
                    (uint16_t)(((uint16_t)(b>>3)<<11)|
                     ((uint16_t)(g>>2)<<5)|(r>>3));
                row[j]=(uint8_t)v;row[j+1]=(uint8_t)(v>>8);
            }
        }
    }
    return 0;
}
