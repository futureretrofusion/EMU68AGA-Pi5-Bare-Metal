/* Display ownership shared by the proven P53 guest-P96 path and P61.
 * No chipset timing/USB/68k CPU behavior is changed. */
#ifndef FRF_PI5_P61_DISPLAY_OWNER_H
#define FRF_PI5_P61_DISPLAY_OWNER_H
typedef struct {
 unsigned rtg_presented;
 unsigned native_after_rtg;
} frf_p61_owner_t;
/* 0=render RTG if available or hold last RTG; 1=native canvas.
 * A request to native must not destroy the only valid RTG display before
 * a useful AGA frame is available. Preserve native ownership during later
 * intentional blank frames. */
static inline unsigned frf_p61_choose(frf_p61_owner_t *s,
   unsigned has_rtg,unsigned native_picture,unsigned native_enabled,
   unsigned requested,unsigned pi4_native){
 const unsigned useful=native_picture && native_enabled;
 if(requested==2u && has_rtg)return 0u;
 if(s->native_after_rtg){
    if(requested==2u && has_rtg)return 0u;
    return 1u;
 }
 if(s->rtg_presented){
    if(useful && (requested==1u || pi4_native || !has_rtg))return 1u;
    return 0u;
 }
 if(has_rtg && requested!=1u)return 0u;
 if(has_rtg && !useful)return 0u;
 return 1u; /* Kickstart before first RTG list */
}
static inline void frf_p61_commit_rtg(frf_p61_owner_t *s){
 s->rtg_presented=1u;s->native_after_rtg=0u;
}
static inline void frf_p61_commit_native(frf_p61_owner_t *s){
 if(s->rtg_presented)s->native_after_rtg=1u;
}
#endif
