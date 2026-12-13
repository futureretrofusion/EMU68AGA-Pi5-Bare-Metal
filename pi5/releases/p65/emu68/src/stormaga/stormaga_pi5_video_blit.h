#ifndef FRF_STORMAGA_PI5_VIDEO_BLIT_H
#define FRF_STORMAGA_PI5_VIDEO_BLIT_H
#include <stdint.h>
int stormaga_pi5_video_blit(
    volatile void *dst,uint32_t dst_bytes,uint32_t pitch,
    uint32_t width,uint32_t height,uint32_t depth,uint32_t order,
    const uint32_t *argb);
#endif
