/* IEC 60958 PCM packing and Pi5 MAI threshold helpers.
 * PCM is signed 16-bit, expanded to 24-bit without signed left shift. */
#ifndef P78_HDMI_PCM_H
#define P78_HDMI_PCM_H
#include <stdint.h>
static inline uint32_t p78_iec958(int16_t pcm,unsigned frame){
    static const uint8_t status[5]={4,0,0,2,0xdb}; /* 48 kHz, 24-bit container */
    uint32_t v=(uint32_t)(uint16_t)pcm<<12;
    frame%=192;
    if(frame<40 && ((status[frame/8]>>(frame%8))&1u))v|=1u<<30;
    if(__builtin_parity(v))v|=1u<<31;
    if(!frame)v|=15u;
    return v;
}
static inline uint32_t p78_mai_thr(unsigned d){
    return d ? ((16u<<23)|(16u<<15)|(28u<<7)|28u) : 0x10101010u;
}
#endif
