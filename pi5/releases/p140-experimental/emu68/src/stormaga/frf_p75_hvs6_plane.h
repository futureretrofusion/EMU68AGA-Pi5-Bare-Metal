/* SPDX-License-Identifier: GPL-2.0-only
 * FRF P75 Pi5 native HVS6 descriptor builder - PORT of basic unity
 * linear RGB plane layout from Linux vc4_plane.c (BCM2712).
 *
 * This is a pure descriptor PREPARATION routine. It does NOT access MMIO,
 * allocate UPM or DMA/IOMMU resources, or steal a firmware-owned channel.
 * Callers must externally prove HVS IOVA accessibility and own the UPM.
 */
#ifndef FRF_P75_HVS6_PLANE_H
#define FRF_P75_HVS6_PLANE_H
#include <stdint.h>
enum { FRF_P75_HVS_PLANE_WORDS=9 };
typedef struct {
 uint32_t src_w,src_h,pitch;   /* unscaled visible source */
 uint8_t fmt,order;          /* genuine HVS6 format and pixel-order */
 uint8_t bytes_per_pixel;
 uint8_t hvs_gen;            /* 6=C, 7=D */
 uint64_t verified_hvs_iova; /* already mapped, not an unvalidated CPU PA */
 uint16_t upm_word_base;     /* allocated by HVS UPM manager */
 uint8_t upm_handle;        /* allocated handle 1..32 */
 uint8_t upm_buffer_lines;  /* 0..3 for 2,4,8,16 rows */
 uint8_t dma_verified;      /* from actual platform map, never guessed */
 uint8_t hvs_owned;         /* exclusive takeover, never guessed */
} frf_p75_hvs_unity_t;
static inline int frf_p75_hvs6_prepare_unity(
   const frf_p75_hvs_unity_t *p,uint32_t list[FRF_P75_HVS_PLANE_WORDS]){
 if(!p||!list||!p->hvs_owned||!p->dma_verified||p->src_w==0||
    p->src_h==0||p->src_w>8192u||p->src_h>8192u||
    p->pitch>UINT32_C(0x1ffff)||p->order>3u||
    (p->hvs_gen!=6u&&p->hvs_gen!=7u)||
    p->upm_handle<1u||p->upm_handle>32u||
    p->upm_word_base>8191u||p->upm_buffer_lines>3u||
    p->verified_hvs_iova>UINT64_C(0xffffffffff))return -1;
 unsigned bpp=0u;
 switch(p->fmt){
  case 2u:case 4u:bpp=2u;break;
  case 5u:bpp=3u;break;
  case 7u:bpp=4u;break;
  default:return -2; /* CLUT palette+UPM not ported yet */
 }
 if(p->bytes_per_pixel!=bpp||p->pitch<(uint64_t)p->src_w*bpp)return -3;
 const uint32_t valid=UINT32_C(1)<<30;
 const uint32_t next=(uint32_t)FRF_P75_HVS_PLANE_WORDS<<24;
 const uint32_t unity=UINT32_C(1)<<15;
 const uint32_t gen_d_alpha=p->hvs_gen==7u?3u<<18:0u;
 list[0]=valid|next|unity|gen_d_alpha|((uint32_t)p->order<<13)|p->fmt;
 list[1]=0u; /* top-left of scanout. 1:1 no scaler */
 /* fixed global alpha: C step in CTRL2[31:30], D step in CTRL0[19:18] */
 list[2]=((p->hvs_gen==6u)?(UINT32_C(1)<<30):0u)|
         (UINT32_C(0xfff)<<4);
 list[3]=((p->src_h-1u)<<16)|(p->src_w-1u);
 list[4]=UINT32_C(0xc0c0c0c0); /* HVS updates this context */
 list[5]=((uint32_t)p->upm_word_base<<16)|
         ((uint32_t)(p->upm_handle-1u)<<10)|
         ((uint32_t)p->upm_buffer_lines<<8)|
         (uint32_t)(p->verified_hvs_iova>>32);
 list[6]=(uint32_t)p->verified_hvs_iova;
 list[7]=p->pitch;
 list[8]=UINT32_C(0x80000000); /* display list terminator */
 return 0;
}
#endif
