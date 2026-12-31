/* SPDX-License-Identifier: GPL-2.0-only
 * P38 — Pi 5 adapter for the ORIGINAL Pi 4 RTG handoff state machine.
 * No MMIO hardware access and no framebuffer writes in this adapter.
 * A decoded+validated external P96 display list is the sole external
 * owner signal. The production Pi 5 presenter is a separate backend.
 */
#ifndef FRF_PI5_PI4_RTG_ADAPTER_P38_H
#define FRF_PI5_PI4_RTG_ADAPTER_P38_H
#include "frf_pi4_rtg_handoff_p38.h"
#include "frf_pi5_vc4shadow_p36.h"
typedef struct {
    frf_rtg_handoff h;
    frf_desktop_return d;
    frf_native_claim c;
    unsigned native_list_a, native_list_b;
    unsigned external_qualified;
    unsigned verified_rtg_frames;
} frf_pi5_pi4_rtg_adapter_p38_t;
static inline void frf_pi5_pi4_rtg_init_p38(
        frf_pi5_pi4_rtg_adapter_p38_t *a,
        unsigned boot_list,unsigned own_a,unsigned own_b) {
    if(!a)return;
    *a=(frf_pi5_pi4_rtg_adapter_p38_t){0};
    a->native_list_a=own_a;
    a->native_list_b=own_b;
    frf_rtg_handoff_init(&a->h,boot_list);
}
/* Mirrors Pi4 R150A native/RTG policy. Returns 1 if native is allowed
 * to present; caller paints RTG ONLY if it also has a validated surface.
 * Never interpret blank native frames as proof that P96 owns HDMI.
 */
static inline int frf_pi5_pi4_native_visible_p38(
        frf_pi5_pi4_rtg_adapter_p38_t *a,
        unsigned live,unsigned own,unsigned native,
        int display_lines,int had_data,uint32_t vbr,uint64_t copper,
        int picture,int explicit_leave,int rtg_surface_valid) {
    if(!a)return 1;
    const int external=rtg_surface_valid &&
          live!=0 && live!=a->h.boot_list &&
          live!=a->native_list_a && live!=a->native_list_b;
    int claim=frf_native_claim_step(&a->c,&a->d,
        external||a->h.rtg_owns,own,native,
        display_lines,had_data,vbr,copper,picture);
    int rtg=frf_rtg_handoff_step(&a->h,live,a->native_list_a,
        a->native_list_b,claim,external,own);
    int context_native=native;
    if(external&&!a->d.known&&!had_data)context_native=0;
    if(a->d.release_latch&&!own)context_native=claim;
    int restored=frf_desktop_return_step(&a->d,external,own,
                         context_native,vbr,copper,explicit_leave);
    if(restored){
        a->h.rtg_owns=1;
        a->h.saw_native_off=!native;
        a->h.prev_native=!!claim;
        a->c.useful_run=0;
        return 0;
    }
    if(rtg&&external)++a->verified_rtg_frames;
    a->external_qualified=(unsigned)external;
    return frf_native_present(claim,own,rtg,0);
}
/* Native HDMI owns a virtual own-list ONLY after an actual P96
 * display has been observed and the Pi4 RTG handoff has released it.
 * Booting native first never blocks Workbench's first RTG takeover. */
static inline unsigned frf_pi5_p39_native_latch(unsigned surface,
        int native_visible,const frf_pi5_pi4_rtg_adapter_p38_t *a){
 return (surface&&native_visible&&a&&
         a->h.takeovers>0u&&!a->h.rtg_owns)?1u:0u;
}
#endif
