/* P65 Pi5 RTG/native switch ownership (independent host tests).
 * A fresh VideoCore.card SetSwitch command is a real display ownership
 * transition. It must not be vetoed merely because a WHDLoad game has
 * not yet enabled its bitplanes. Keep the P61/Pi4 native picture
 * heuristics only when no explicit command establishes ownership.
 */
#ifndef FRF_PI5_P65_DISPLAY_OWNER_H
#define FRF_PI5_P65_DISPLAY_OWNER_H
#include "frf_pi5_p61_display_owner.h"
typedef struct {
 unsigned seen_seq;
 unsigned explicit_owner;
 unsigned native_requests,rtg_requests,blank_native_claims;
} frf_p65_owner_t;
static inline unsigned frf_p65_choose(frf_p65_owner_t *s,
     frf_p61_owner_t *legacy,unsigned has_rtg,
     unsigned picture,unsigned native_enabled,
     unsigned requested,unsigned sequence,unsigned pi4_native){
 if(!s||!legacy)return 1u;
 if(sequence!=s->seen_seq){
    s->seen_seq=sequence;
    if(requested==1u){
       s->explicit_owner=1u;
       s->native_requests++;
    }else if(requested==2u){
       s->explicit_owner=2u;
       s->rtg_requests++;
    }
 }
 if(s->explicit_owner==1u){
    if(legacy->rtg_presented&&!(picture&&native_enabled))
       s->blank_native_claims++;
    return 1u;
 }
 if(s->explicit_owner==2u && has_rtg)return 0u;
 /* No verified command: do not fabricate native ownership from
  * an ordinary desktop requester or a stale native bitmap. */
 return (unsigned)frf_p61_choose(legacy,has_rtg,picture,native_enabled,
                   0u,pi4_native);
}
static inline unsigned frf_p65_native_explicit(const frf_p65_owner_t *s){
 return s&&s->explicit_owner==1u;
}
#endif
