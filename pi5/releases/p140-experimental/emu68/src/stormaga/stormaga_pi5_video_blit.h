#ifndef FRF_STORMAGA_PI5_VIDEO_BLIT_H
#define FRF_STORMAGA_PI5_VIDEO_BLIT_H
#include <stdint.h>
/* one AGA frame (800 x 286, native words 0xAARRGGBB) on its way to the framebuffer */
typedef struct {
    void *dst; const uint32_t *argb; uint32_t bytes,pitch,w,h,depth,order,disp_w,disp_h,vic;
    int ntsc,win_ok,x0,x1,y0,y1,bare;
} stormaga_p130_job_t;
int stormaga_p130_begin(const stormaga_p130_job_t *j);
unsigned stormaga_p130_row(void);
int stormaga_p130_part(void);                   /* less than a row; 1: more of it to come */
int stormaga_p130_bare(void);                   /* P140: the frame is the menu alone, over a Picasso96 screen */
int stormaga_p130_window(uint32_t *x,uint32_t *y,uint32_t *w,uint32_t *h);
int stormaga_pi5_video_blit(volatile void *dst,uint32_t dst_bytes,uint32_t pitch,uint32_t width,uint32_t height,uint32_t depth,uint32_t order,const uint32_t *argb);
/* agaboot's display words for $DFF1F2, as on the Pi 4 */
int stormaga_pi5_agaboot_write(uint16_t value);
#endif
