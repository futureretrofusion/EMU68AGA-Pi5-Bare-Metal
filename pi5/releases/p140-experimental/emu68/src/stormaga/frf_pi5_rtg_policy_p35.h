/* SPDX-License-Identifier: MIT
 * P35: deterministic Pi5 front-buffer request policy, with safe boot fallback.
 * Unlike P34, FALSE ega_native_active alone NEVER makes us yield.
 * 0x8001 requests RTG; HVS takeover must actually occur before we yield.
 * 0x8000 requests native and takes effect immediately.
 * No HVS register writes and no framebuffer ownership mutation.
 */
#ifndef FRF_PI5_RTG_POLICY_P35_H
#define FRF_PI5_RTG_POLICY_P35_H
#include <stdint.h>
enum { FRF_FRONT_UNKNOWN_P35=0u,
       FRF_FRONT_RTG_P35=1u,
       FRF_FRONT_NATIVE_P35=2u };
typedef struct {
    uint8_t yielded;
    uint8_t external_idle_frames;
    uint8_t front_request;
    uint8_t reserve;
    uint32_t switches;
} frf_pi5_rtg_policy_p35_t;
static inline int frf_pi5_rtg_policy_step_p35(
    frf_pi5_rtg_policy_p35_t *p,
    unsigned requested_front,
    unsigned external_scanout_confirmed,
    unsigned native_display_lines,
    unsigned native_frame_had_data)
{
    int native;
    if (!p) return 1;
    p->front_request=(uint8_t)requested_front;
    if (requested_front==FRF_FRONT_NATIVE_P35) {
        native=1;
        p->external_idle_frames=0;
    } else if (requested_front==FRF_FRONT_RTG_P35) {
        /* Intent is not takeover. The Pi4 VideoCore.card driver cannot
         * implicitly turn the Pi5 HVS hardware into a valid RTG plane. */
        native=!external_scanout_confirmed;
        p->external_idle_frames=0;
    } else {
        /* Unmodified P96: only a live external HVS scanout plus persistent
         * native inactivity can yield. Ignore the early ROM blank frame. */
        if (!external_scanout_confirmed ||
            native_frame_had_data || native_display_lines) {
            native=1;
            p->external_idle_frames=0;
        } else {
            if (p->external_idle_frames<8u)
                p->external_idle_frames++;
            native=p->external_idle_frames<4u;
        }
    }
    if ((unsigned)!native!=p->yielded) {
        p->yielded=(uint8_t)!native;
        p->switches++;
    }
    return native;
}
#endif
