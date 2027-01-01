/* SPDX-License-Identifier: MIT
 * P104 dedicated AGAStorm shortcut routing. Based on tested P94/P90 HID filter.
 * ANY press order, no 750-ms hold or release required:
 *   LCtrl+LShift+F11 -> PSCI ARM reset
 *   LAlt+LShift+F12 -> ARM diagnostics; LCtrl+LAlt+F12 -> AGAStorm menu.
 *
 * Source is real USB HID boot-keyboard report from USB CPU1.
 * Bad/rollover reports do not fire OR rearm. No repeated toggles during
 * held chord. Right-hand modifiers can coexist but not substitute for
 * left-hand keys. Amiga LGUI/RGUI 0x66/0x67 mapping remains unchanged.
 */
#ifndef FRF_PI5_HOST_HOTKEYS_P104_H
#define FRF_PI5_HOST_HOTKEYS_P104_H
#include <stdint.h>
#include "pi5_usb_ring_v130.h"
#define P90_OSD_SEQ UINT32_C(0xf80)
#define P90_RESET_SEQ UINT32_C(0xf81)
#define P90_RESET_CHORD_MOD UINT8_C(0x03) /* LCtrl+LShift */
#define P90_OSD_CHORD_MOD UINT8_C(0x06) /* LShift+LAlt */
#define P90_USAGE_F11 UINT8_C(0x44)
#define P90_USAGE_F12 UINT8_C(0x45)
typedef struct {
    uint8_t reset_active,osd_active;
    uint8_t reset_suppress,osd_suppress,aga_suppress;
    uint8_t aga_chord_active,menu_prev_key;
    uint32_t invalid_reports;
    uint32_t osd_posts,reset_posts;
} p90_host_keys_t;
static inline int p90_has_key(const uint8_t report[8],uint8_t usage) {
    for(unsigned i=2u;i<8u;i++)if(report[i]==usage)return 1;
    return 0;
}
/* Invalid report has no release authority. Before untrusted boot-keyboard
 * transfer is recovered, never manufacture a reset event. */
static inline void p90_hotkeys_fault(p90_host_keys_t *h){
    if(h)++h->invalid_reports;
}
static inline int p90_filter_hotkeys(
        volatile pi5_usb_ring_v130_t *ring,p90_host_keys_t *h,
        const uint8_t report[8],uint8_t clean[8]) {
    if(!ring||!h||!report||!clean)return -1;
    /* Reserved byte is mandated zero by the USB boot keyboard protocol. */
    if(report[1]){
        p90_hotkeys_fault(h);
        return -1;
    }
    for(unsigned i=2u;i<8u;i++)if(report[i]>=1u&&report[i]<=3u){
        p90_hotkeys_fault(h);
        return -1;
    }
    for(unsigned i=0u;i<8u;i++)clean[i]=report[i];
    const uint8_t mods=report[0];
    const unsigned reset= (mods&P90_RESET_CHORD_MOD)==P90_RESET_CHORD_MOD &&
                          p90_has_key(report,P90_USAGE_F11);
    /* P104: LAlt+LShift+F12 ONLY is our independent ARM debug OSD.
     * Ctrl+LAlt+F12 belongs solely to the dedicated AGAStorm menu.
     * Neither legacy ctrl combination may trigger our ARM overlay. */
    const unsigned osd=p90_has_key(report,P90_USAGE_F12) &&
                     ((mods&UINT8_C(0x07))==P90_OSD_CHORD_MOD);
    const unsigned aga=p90_has_key(report,P90_USAGE_F12) &&
                     ((mods&UINT8_C(0x07))==UINT8_C(0x05));
    if(aga && !h->aga_chord_active) {
        h->aga_suppress|=UINT8_C(0x05);
        ring->b[0xf82u]=(uint8_t)(ring->b[0xf82u]+1u);
        pi5_usb_ring_barrier_v130();
    }
    h->aga_chord_active=(uint8_t)aga;
    const unsigned menu_open=ring->b[0xf86u]!=0u;
    uint8_t nav=0u;
    if(menu_open && !aga){
        for(unsigned i=2u;i<8u;i++){
            uint8_t k=report[i];
            if(k==0x52u||k==0x51u||k==0x50u||k==0x4fu||
               k==0x28u||k==0x29u){nav=k;break;}
        }
    }
    if(nav && nav!=h->menu_prev_key){
        ring->b[0xf83u]=nav;
        pi5_usb_ring_barrier_v130();
        ring->b[0xf84u]=(uint8_t)(ring->b[0xf84u]+1u);
        pi5_usb_ring_barrier_v130();
    }
    h->menu_prev_key=nav;
    /* These latches change ONLY for complete, valid HID keyboard reports. */
    const unsigned fire_reset=reset&&!h->reset_active;
    const unsigned fire_osd=osd&&!h->osd_active;
    h->reset_active=(uint8_t)reset;h->osd_active=(uint8_t)osd;
    if(fire_reset){
        h->reset_suppress|=P90_RESET_CHORD_MOD;
        ring->b[P90_RESET_SEQ]=(uint8_t)(ring->b[P90_RESET_SEQ]+1u);
        pi5_usb_ring_barrier_v130();
        ++h->reset_posts;
    }
    if(fire_osd){
        h->osd_suppress|=P90_OSD_CHORD_MOD;
        ring->b[P90_OSD_SEQ]=(uint8_t)(ring->b[P90_OSD_SEQ]+1u);
        pi5_usb_ring_barrier_v130();
        ++h->osd_posts;
    }
    /* Once captured, keep the left modifiers hidden from guest until
     * each is physically released. Do not consume Amiga L/R GUI. */
    h->reset_suppress &= mods;
    h->osd_suppress &= mods;
    h->aga_suppress &= mods;
    clean[0]=(uint8_t)(mods&~(h->reset_suppress|h->osd_suppress|h->aga_suppress));
    for(unsigned i=2u;i<8u;i++) {
        if(clean[i]==P90_USAGE_F11&&reset)clean[i]=0;
        if(clean[i]==P90_USAGE_F12&&(osd||aga))clean[i]=0;
        if(menu_open && (clean[i]==0x52u||clean[i]==0x51u||
           clean[i]==0x50u||clean[i]==0x4fu||
           clean[i]==0x28u||clean[i]==0x29u))clean[i]=0;
    }
    return 1;
}
#endif
