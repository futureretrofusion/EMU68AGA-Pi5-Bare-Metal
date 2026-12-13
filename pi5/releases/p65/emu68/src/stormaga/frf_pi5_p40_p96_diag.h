/* SPDX-License-Identifier: MIT
 * P40 side-effect-free Picasso96 display-list probe.
 * Sampled shadow values cannot prove a guest WRITE when the value is unchanged.
 * Never call the shadow list parser on unknown address or unverified size.
 */
#ifndef FRF_PI5_P40_P96_DIAG_H
#define FRF_PI5_P40_P96_DIAG_H
#include <stdint.h>
#include <stddef.h>
#include "frf_pi5_vc4shadow_p36.h"
enum {
 FRF_P40_NO_SHADOW=0u, FRF_P40_ZERO_SELECTOR=1u,
 FRF_P40_LIST_OOB=2u, FRF_P40_NO_PLANE=3u,
 FRF_P40_UNSUPPORTED=4u,FRF_P40_VALID_PLANE=5u,
 FRF_P40_BAD_FB_MAP=6u,FRF_P40_BLIT_OK=7u,
 FRF_P40_BLIT_FAILED=8u
};
typedef struct {
    uint32_t sel, c4, c6, change_count, samples, valid_count;
    uint32_t first_sel, observed_nonzero, vbl, source, pitch;
    uint32_t src_pa, src_reject, blits, native_frames;
    uint32_t vc4_mem_base,vc4_mem_size;
    uint8_t status,first_valid_seen,last_layout,pad;
} frf_p40_p96_diag_t;
static inline unsigned frf_p40_probe_p96_shadow(
  frf_p40_p96_diag_t *d,const volatile uint8_t *shadow,
  size_t mapped_bytes,frf_p36_plane_t *plane)
{
 if(!d)return FRF_P40_NO_SHADOW;
 if(!shadow || mapped_bytes<0x5000u) {
   d->status=FRF_P40_NO_SHADOW;return d->status;
 }
 const uint32_t sel=frf_p36_readle32(shadow,0x24u);
 if(!d->samples)d->first_sel=sel;
 else if(d->sel!=sel && d->change_count<UINT32_MAX)d->change_count++;
 d->sel=sel;d->samples++;
 if(sel)d->observed_nonzero=1;
 d->c4=d->c6=0;
 if(sel>=4096u){
   d->status=FRF_P40_LIST_OOB;return d->status;
 }
 const size_t off4=0x2000u+(size_t)sel*4u;
 const size_t off6=0x4000u+(size_t)sel*4u;
 if(off4>mapped_bytes || 4u>mapped_bytes-off4 ||
    off6>mapped_bytes || 4u>mapped_bytes-off6) {
   d->status=FRF_P40_LIST_OOB;return d->status;
 }
 d->c4=frf_p36_readle32(shadow,off4);
 d->c6=frf_p36_readle32(shadow,off6);
 if(!d->c4&&!d->c6){
   d->status=sel?FRF_P40_NO_PLANE:FRF_P40_ZERO_SELECTOR;
   return d->status;
 }
 frf_p36_plane_t tmp={0};
 if(!frf_p36_decode_primary(shadow,&tmp)){
   d->status=FRF_P40_UNSUPPORTED;
   return d->status;
 }
 d->status=FRF_P40_VALID_PLANE;
 d->last_layout=tmp.layout;
 d->first_valid_seen=1;
 d->valid_count++;
 d->source=tmp.source_guest;
 d->pitch=tmp.pitch;
 if(plane)*plane=tmp;
 return d->status;
}
#endif
