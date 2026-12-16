#ifndef FRF_STORMAGA_PI5_VIDEO_BLIT_H
#define FRF_STORMAGA_PI5_VIDEO_BLIT_H
#include <stdint.h>
int stormaga_pi5_video_blit(
    volatile void *dst,uint32_t dst_bytes,uint32_t pitch,
    uint32_t width,uint32_t height,uint32_t depth,uint32_t order,
    const uint32_t *argb);
int stormaga_pi5_video_blit_calibrated(volatile void *dst,uint32_t dst_bytes,
    uint32_t pitch,uint32_t width,uint32_t height,
    uint32_t depth,uint32_t order,const uint32_t *argb,
    uint32_t display_width,uint32_t display_height);
/* The actual AGABoot commands from Pi4's guest control port $DFF1F2. */
int stormaga_pi5_agaboot_write(uint16_t value);
/* P104 AGAStorm 1.125 native display-control menu (Pi5 subset). */
unsigned stormaga_pi5_osd_p104_visible(void);
void stormaga_pi5_osd_p104_control(unsigned cmd);
#endif
