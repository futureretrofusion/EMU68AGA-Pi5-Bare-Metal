/* The existing proven Pi5 virtual CIA (ports, timers, IRQ).
 * This adapter does NOT emulate physical PiStorm FPGA/Amiga bus pins. */
#include <stddef.h>
#include "stormaga_cia.h"
#define PAL_LINES_HZ 15600u
#define CIA_CLOCK_HZ 709379u
volatile uint32_t stormaga_cia_frame_lines=312u;     /* 262: NTSC */
void frf_stormaga_cia_reset(frf_stormaga_cia_t *c){
    if(!c)return;
    *c=(frf_stormaga_cia_t){0};
    pi5_cia_v60_reset(&c->ports);
    c->keyboard_sdr=0xffu;
    for(int n=0;n<2;n++)pi5_cia_timers_v98_reset(&c->timer[n]);
}
int frf_stormaga_cia_read(frf_stormaga_cia_t *c,uint32_t a,
                           unsigned sz,uint32_t *v){
    if(!c||!v)return 0;
    int chip=0;unsigned reg=0;
    if(!pi5_cia_v60_decode(a,(int)sz,&chip,&reg))return 0;
    uint8_t b=0xffu;
    /* CIA-A keyboard serial data is not one of the timer registers. */
    if(chip==0 && reg==12u){*v=__atomic_load_n(&c->keyboard_sdr,__ATOMIC_ACQUIRE);return 1;}
    if(reg<=3u){
        if(!pi5_cia_v60_read(&c->ports,chip,reg,&b))return 0;
    }else {
        if(reg==11u)return 0; /* alarm not yet supplied */
        b=pi5_cia_timers_v118_read(&c->timer[chip],reg);
        if(reg==13u){ /* reading 8520 ICR clears all pending flags */
            __atomic_store_n(&c->edges[chip].prior_masked_pending,0u,__ATOMIC_RELEASE);
#ifdef FRF_PI5_P43_USB_DIAG
            if(chip==0) ++c->keyboard_icr_reads;
#endif
        }
    }
    *v=b;return 1;
}
int frf_stormaga_cia_write(frf_stormaga_cia_t *c,uint32_t a,
                            unsigned sz,uint32_t val){
    if(!c)return 0;
    int chip=0;unsigned reg=0;
    if(!pi5_cia_v60_decode(a,(int)sz,&chip,&reg))return 0;
    if(reg<=3u)return pi5_cia_v60_write(&c->ports,chip,reg,(uint8_t)val);
    if(reg==11u)return 0;
    pi5_cia_timers_v98_write(&c->timer[chip],reg,(uint8_t)val);
    if(chip==0 && reg==14u && __atomic_load_n(&c->keyboard_waiting,__ATOMIC_ACQUIRE)){
        /* Kickstart acknowledges a serial key by toggling SP mode on
         * CIA-A CRA bit6. Keep FIFO backpressure until that occurs. */
        if(val&0x40u)c->keyboard_high=1u;
        else if(c->keyboard_high){
            c->keyboard_high=0u;
            __atomic_store_n(&c->keyboard_waiting,0u,__ATOMIC_RELEASE);
#ifdef FRF_PI5_P43_USB_DIAG
            ++c->keyboard_acks;
#endif
        }
    }
    return 1;
}
void frf_stormaga_cia_line(frf_stormaga_cia_t *c){
    if(!c)return;
    c->frac+=CIA_CLOCK_HZ;
    const unsigned ticks=c->frac/PAL_LINES_HZ;
    c->frac%=PAL_LINES_HZ;
    for(int n=0;n<2;n++)pi5_cia_timers_v98_advance(&c->timer[n],ticks);
    c->lines++;
    pi5_cia_timers_v98_frames(&c->timer[1],c->lines); /* CIA-B HSync */
    if(c->lines%stormaga_cia_frame_lines==0u){
        ++c->frames;
        pi5_cia_timers_v98_frames(&c->timer[0],c->frames); /* CIA-A VBlank */
    }
}
uint8_t frf_stormaga_cia_poll_irqs(frf_stormaga_cia_t *c){
    if(!c)return 0;
    uint8_t events=0u;
    if(pi5_cia_irq_v106_poll(&c->edges[0],&c->timer[0]))events|=1u;
    if(pi5_cia_irq_v106_poll(&c->edges[1],&c->timer[1]))events|=2u;
    return events;
}


/* Original keyboard wiring: raw Amiga make/break becomes CIA SDR bitstream
 * and bit3 serial IRQ. This is called only for genuine LE RP1 USB reports.
 * No guessed synthetic key or auto-repeat, and no dropped FIFO events. */
int frf_stormaga_cia_usb_key(frf_stormaga_cia_t *c,uint8_t raw){
    if(!c || __atomic_load_n(&c->keyboard_waiting,__ATOMIC_ACQUIRE))return 0;
    __atomic_store_n(&c->keyboard_sdr,(uint8_t)~((raw<<1)|(raw>>7)),__ATOMIC_RELEASE);
    c->keyboard_high=0u;
    __atomic_store_n(&c->keyboard_waiting,1u,__ATOMIC_RELEASE);
    __atomic_fetch_or(&c->timer[0].icr_pending,8u,__ATOMIC_RELEASE);
    ++c->keyboard_events;
#ifdef FRF_PI5_P43_USB_DIAG
    c->keyboard_last_raw=raw;
#endif
    return 1;
}
