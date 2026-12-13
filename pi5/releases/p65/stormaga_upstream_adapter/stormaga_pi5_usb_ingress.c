/* SPDX-License-Identifier: MIT */
#include "stormaga_pi5_usb_ingress.h"
int frf_stormaga_pi5_usb_drain(frf_stormaga_pi5_bus_t *b,
       volatile pi5_usb_ring_v130_t *ring,unsigned budget){
    if(!b || !ring || !pi5_usb_ring_ready_v130(ring))return -1;
    if(budget>PI5_USB_RING_MAX_CONSUME)
        budget=PI5_USB_RING_MAX_CONSUME;
    int delivered=0;
    for(unsigned i=0;i<budget;i++){
        pi5_usb_mouse_v130_t e={0};
        const int rc=pi5_usb_ring_take_v130(ring,&e);
        if(rc==0)break;
        if(rc<0)continue; /* dropped corrupt report counted by ring */
        uint8_t usb_report[4]={e.buttons,(uint8_t)e.dx,
                               (uint8_t)e.dy,(uint8_t)e.wheel};
        if(frf_stormaga_pi5_usb_mouse(b,usb_report,4u))
            delivered++;
    }
    return delivered;
}

/* A key must not disappear while CIA serial handshake is pending.
 * Read the slot without moving tail; only advance tail after recipient
 * accepts the raw Amiga keycode. No synthetic keyboard input. */
int frf_stormaga_pi5_usb_drain_keys(
     volatile pi5_usb_ring_v130_t *ring,
     frf_stormaga_key_accept_fn accept,void *ctx,unsigned budget){
    if(!ring || !accept || !pi5_usb_ring_ready_v130(ring))return -1;
    if(budget>PI5_USB_RING_MAX_CONSUME)
        budget=PI5_USB_RING_MAX_CONSUME;
    int done=0;
    for(unsigned i=0;i<budget;i++){
        const unsigned tail=ring->b[KBD_TAIL203]&KBD_MASK203;
        pi5_usb_ring_barrier_v130();
        if(tail==(ring->b[KBD_HEAD203]&KBD_MASK203))break;
        uint8_t raw=ring->b[KBD_DATA203+tail];
        if(!accept(ctx,raw))break;
        uint8_t consumed=0;
        if(!pi5_kbd_take203(ring,&consumed) || consumed!=raw)return -1;
        done++;
    }
    return done;
}
