/* P66 native video probe: sampling only, never changes AGA pixels.
 * Input is donor 800x286 decoded 32-bit ARGB. Each 8th pixel/row
 * is sampled to bound CPU2 cost; a tiny unaligned sprite may be missed.
 */
#ifndef FRF_PI5_P66_NATIVE_PROBE_H
#define FRF_PI5_P66_NATIVE_PROBE_H
#include <stdint.h>
typedef struct {
    uint32_t samples;
    uint32_t colored;
    uint32_t varying;
    uint32_t first;
} frf_p66_pixel_probe_t;
static inline frf_p66_pixel_probe_t frf_p66_sample_native(
 const uint32_t *argb,unsigned width,unsigned height,unsigned pitch_pixels)
{
    frf_p66_pixel_probe_t r={0,0,0,0};
    if(!argb||!width||!height||width>800u||height>286u||
       pitch_pixels<width)return r;
    for(unsigned y=0;y<height;y+=8u)
        for(unsigned x=0;x<width;x+=8u) {
            const uint32_t rgb=argb[(uint64_t)y*pitch_pixels+x]&0x00ffffffu;
            if(!r.samples)r.first=rgb;
            if(rgb)r.colored++;
            if(rgb!=r.first)r.varying++;
            r.samples++;
        }
    return r;
}
#endif
