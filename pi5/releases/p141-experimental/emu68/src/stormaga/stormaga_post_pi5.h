#ifndef STORMAGA_POST_PI5_H
#define STORMAGA_POST_PI5_H
#include <stdint.h>
/* P131: the boot screen's data boxes, on the right as on the Pi 3 and Pi 4 */
typedef struct {
    const char *build; uint32_t w,h,vic,depth,stage,online,err,audio,pad_id,fault,esr,elr,far_hi,far_lo; char dev[8][64];
} stormaga_post_t;
typedef void (*stormaga_post_rect_t)(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint8_t r,uint8_t g,uint8_t b);
void stormaga_post_draw(const stormaga_post_t *p,stormaga_post_rect_t rect);
#endif
