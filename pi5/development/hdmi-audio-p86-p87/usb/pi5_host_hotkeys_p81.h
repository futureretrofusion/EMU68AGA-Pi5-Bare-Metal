/* P81: native ARM host hotkeys, isolated from Amiga key queue.
 * F12: one OSD event on down-edge.
 * LeftCtrl+LeftShift+F11: sustained 750ms, full release, one ARM reset event.
 * Producer is LE USB core1, consumer is BE chipset core2.
 * Byte-only event counters at 0xf80 and 0xf81 in the existing ring page.
 */
#ifndef FRF_PI5_HOST_HOTKEYS_P81_H
#define FRF_PI5_HOST_HOTKEYS_P81_H
#include <stdint.h>
#include "pi5_usb_ring_v130.h"
#define P81_OSD_SEQ 0xf80u
#define P81_RESET_SEQ 0xf81u
typedef struct {
    uint8_t f12_down;
    uint8_t combo_down;
    uint8_t reset_armed;
    uint64_t combo_start;
} p81_host_keys_t;
static inline int p81_hid_key(const uint8_t r[8],uint8_t key){
    for(unsigned i=2;i<8;i++)if(r[i]==key)return 1;
    return 0;
}
static inline void p81_filter_hotkeys(pi5_usb_ring_v130_t volatile *ring,
              p81_host_keys_t *h,const uint8_t report[8],uint8_t clean[8],
              uint64_t now,uint64_t freq){
    for(unsigned i=0;i<8;i++)clean[i]=report[i];
    /* Ignore HID rollover: not a full-release event. */
    for(unsigned i=2;i<8;i++)
        if(report[i]>=1u && report[i]<=3u)return;
    const unsigned f12=p81_hid_key(report,69u);
    const unsigned f11=p81_hid_key(report,68u);
    const unsigned ctrlshift=(report[0]&3u)==3u;
    if(f12 && !h->f12_down){
        ring->b[P81_OSD_SEQ]=(uint8_t)(ring->b[P81_OSD_SEQ]+1u);
        pi5_usb_ring_barrier_v130();
    }
    h->f12_down=(uint8_t)f12;
    const unsigned combo=f11 && ctrlshift;
    if(combo && !h->combo_down){
        h->combo_start=now;
        h->reset_armed=0u;
    }
    if(h->combo_down && !combo){
        if(freq && now-h->combo_start>=freq*3u/4u &&
             now-h->combo_start<freq*20u)h->reset_armed=1u;
    }
    if(combo && freq && now-h->combo_start>=freq*3u/4u)
        h->reset_armed=1u;
    h->combo_down=(uint8_t)combo;
    if(!f11 && !(report[0]&3u)){
        if(h->reset_armed){
            /* Only after a real HID full-release report, never on unplug. */
            ring->b[P81_RESET_SEQ]=(uint8_t)(ring->b[P81_RESET_SEQ]+1u);
            pi5_usb_ring_barrier_v130();
        }
        h->reset_armed=0u;
    }
    for(unsigned i=2;i<8;i++)
        if(clean[i]==69u || (combo && clean[i]==68u))clean[i]=0u;
}
#endif
