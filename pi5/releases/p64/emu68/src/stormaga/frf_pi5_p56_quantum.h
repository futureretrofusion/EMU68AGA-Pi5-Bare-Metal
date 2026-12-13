/* BCM2712 P56: bit-exact PAL colour-clock quantum pacing.
 * Pure helper used both by the Pi5 scheduler and host reference tests. */
#ifndef FRF_PI5_P56_QUANTUM_H
#define FRF_PI5_P56_QUANTUM_H
#include <stdint.h>
#define FRF_P56_CCK_HZ 3546895u
#define FRF_P56_CCK_STEP 8u
static inline unsigned frf_p56_step(unsigned hpos,unsigned line_clocks) {
    const unsigned left=line_clocks>hpos?line_clocks-hpos:1u;
    return left<FRF_P56_CCK_STEP?left:FRF_P56_CCK_STEP;
}
static inline uint64_t frf_p56_deadline_advance(uint64_t fp_per_cck,
                                                unsigned step,
                                                uint32_t *carry) {
    const uint64_t value=(uint64_t)*carry+fp_per_cck*(uint64_t)step;
    *carry=(uint32_t)value;
    return value>>32;
}
static inline int frf_p56_crossed_line(uint32_t before,uint32_t after) {
    /* A beam step is <=8 CCK; line changes have a different VPOS or
     * wrap HPos to zero. This also detects dynamically shortened lines. */
    return ((before>>16)&2047u)!=((after>>16)&2047u) ||
          (after&511u)<(before&511u);
}
#endif
