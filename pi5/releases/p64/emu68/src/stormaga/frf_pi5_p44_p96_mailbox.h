/* SPDX-License-Identifier: MIT
 * P44: Pi5-only Emu68 virtual VideoCore property-channel parser.
 * The unmodified Amiga VideoCore.card sends little-endian tag packets in
 * guest Fast RAM. These are the same standard Raspberry Pi property tags
 * used by the Pi3/Pi4 driver; NO Pi5 physical mailbox DMA is performed.
 *
 * Correct response ordering, lengths and end tags are intentionally strict.
 * Unknown operations report an error, never a fabricated success.
 */
#ifndef FRF_PI5_P44_P96_MAILBOX_H
#define FRF_PI5_P44_P96_MAILBOX_H
#include <stdint.h>
#include <stddef.h>
typedef struct {
 uint32_t video_base,video_size,width,height;
 uint32_t frames,tag_last,err_last;
} frf_p44_video_config_t;
static inline uint32_t frf_p44_rd32(const volatile uint8_t *p){
 return (uint32_t)p[0] | (uint32_t)p[1]<<8u |
        (uint32_t)p[2]<<16u | (uint32_t)p[3]<<24u;
}
static inline void frf_p44_wr32(volatile uint8_t *p,uint32_t x){
 p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8u);
 p[2]=(uint8_t)(x>>16u);p[3]=(uint8_t)(x>>24u);
}
/* Transport contract: all bytes already are LITTLE-ENDIAN. Return 1 only
 * when every requested tag was understood and had valid lengths. Caller
 * must validate mapped guest pages before calling this parser. */
static inline int frf_p44_property_reply(volatile uint8_t *b,
      uint32_t capacity,frf_p44_video_config_t *vc){
 if(!b||!vc||capacity<12u||capacity>2048u)return 0;
 const uint32_t n=frf_p44_rd32(b);
 if(n<12u || n>capacity || (n&3u))return 0;
 unsigned off=8u,tags=0u;
 int ok=1,terminated=0;
 /* Two passes: never write a response to a structurally invalid packet. */
 for(unsigned pass=0u;pass<2u;pass++){
   off=8u;tags=0u;terminated=0;ok=1;
   while(off+4u<=n){
     const uint32_t tag=frf_p44_rd32(b+off);
     if(!tag){terminated=1;break;}
     if(off+12u>n||++tags>48u){ok=0;break;}
     const uint32_t value_len=frf_p44_rd32(b+off+4u);
     if(value_len>n-12u-off || value_len>1024u){ok=0;break;}
     const uint32_t step=12u+((value_len+3u)&~3u);
     if(step>n-off){ok=0;break;}
     if(pass==1u){
       const unsigned v=off+12u;
       unsigned r=0u;
       switch(tag){
       case 0x00010006u: /* GET_VC_MEMORY: private Emu68 vc4-mem */
         if(value_len>=8u && vc->video_size>=0x00800000u &&
            vc->video_base>=0x02000000u) {
           frf_p44_wr32(b+v,vc->video_base);
           frf_p44_wr32(b+v+4u,vc->video_size);
           r=8u;
         } break;
       case 0x00040003u: /* GET_PHYSICAL_WIDTH_HEIGHT */
       case 0x00048003u: /* SET_PHYSICAL_WIDTH_HEIGHT */
       case 0x00048004u: /* SET_VIRTUAL_WIDTH_HEIGHT */
         if(value_len>=8u && vc->width && vc->height){
           frf_p44_wr32(b+v,vc->width);
           frf_p44_wr32(b+v+4u,vc->height);
           r=8u;
         } break;
       case 0x00048005u: /* SET_DEPTH (only our existing Pi5 32bpp) */
         if(value_len>=4u && frf_p44_rd32(b+v)==32u)r=4u;
         break;
       case 0x00040008u: /* GET_PITCH requires an allocated framebuffer */
       case 0x00040001u: /* ALLOCATE_FRAMEBUFFER */
       case 0x00048001u: /* RELEASE_FRAMEBUFFER */
       case 0x00038030u: /* unicam clock domain */
       case 0x0000300cu: /* GPU code allocate, unsupported */
       case 0x0003000du: /* GPU code lock, unsupported */
       default:break;
       }
       vc->tag_last=tag;
       if(r)frf_p44_wr32(b+off+8u,0x80000000u|r);
       else {frf_p44_wr32(b+off+8u,0u);ok=0;}
     }
     off+=step;
   }
   if(!terminated || (off+4u>n) || frf_p44_rd32(b+off)!=0u)
       return 0;
   if(pass==0u)continue;
 }
 frf_p44_wr32(b+4u,ok?0x80000000u:0x80000001u);
 vc->err_last=ok?0u:1u;
 ++vc->frames;
 return ok;
}
#endif
