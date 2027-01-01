/* SPDX-License-Identifier: MIT */
#include "stormaga_pi5_bus.h"
#include <stddef.h>
static int valid_width(unsigned w){return w==1u || w==2u || w==4u;}
static int within(uint32_t at,unsigned bytes,uint32_t limit) {
    return at<=limit && bytes<=limit-at;
}
int frf_stormaga_pi5_init(frf_stormaga_pi5_bus_t *b,
                          uint8_t *ram,uint32_t size,int ntsc,int render){
    if(!b || !ram || size<524288u || (size&(size-1u)))return -1;
    /* Never clear caller-owned RAM; only reset adapter statistics. */
    b->chip_ram=ram; b->chip_size=size;
    b->chip_reads=b->chip_writes=0;
    b->custom_reads=b->custom_writes=0;
    b->cia_reads=b->cia_writes=0;
    b->missing_reads=b->missing_writes=b->mouse_packets=0;
    return pi5_aga119_init(&b->chipset,ram,size,ntsc,render);
}
int frf_stormaga_pi5_read(frf_stormaga_pi5_bus_t *b,
                          uint32_t a,unsigned w,uint32_t *out){
    if(!b || !out || !valid_width(w))return 0;
    /* Direct guest-facing big-endian data; no A64 host-endian cast. */
    if(within(a,w,b->chip_size)){
       uint32_t v=0;
       for(unsigned i=0;i<w;i++)v=(v<<8)|b->chip_ram[a+i];
       *out=v;b->chip_reads++;return 1;
    }
    if(a>=0x00dff000u && a<0x00e00000u &&
       within(a-0x00dff000u,w,0x1000u)){
        *out=pi5_aga119_custom_read(&b->chipset,a,(int)w);
        b->custom_reads++;return 1;
    }
    uint64_t val=0;
    if(pi5_aga119_trap_read(&b->chipset,a,(int)w,&val)){
        *out=(uint32_t)val;b->cia_reads++;return 1;
    }
    b->missing_reads++;return 0;
}
int frf_stormaga_pi5_write(frf_stormaga_pi5_bus_t *b,
                           uint32_t a,unsigned w,uint32_t value){
    if(!b || !valid_width(w))return 0;
    if(within(a,w,b->chip_size)){
       for(unsigned i=0;i<w;i++)
           b->chip_ram[a+i]=(uint8_t)(value>>(8u*(w-i-1u)));
       b->chip_writes++;return 1;
    }
    if(a>=0x00dff000u && a<0x00e00000u &&
       within(a-0x00dff000u,w,0x1000u)){
        if(pi5_aga119_custom_write(&b->chipset,a,(int)w,value))return 0;
        b->custom_writes++;return 1;
    }
    if(pi5_aga119_trap_write(&b->chipset,a,(int)w,value)){
        b->cia_writes++;return 1;
    }
    b->missing_writes++;return 0;
}
int frf_stormaga_pi5_usb_mouse(frf_stormaga_pi5_bus_t *b,
                               const uint8_t *data,uint32_t len){
    if(!b || !data || (len!=3u && len!=4u))return 0;
    int result=pi5_aga119_hid_mouse(&b->chipset,data,len);
    if(result<0)return 0;
    b->mouse_packets++;return 1;
}
void frf_stormaga_pi5_run_line(frf_stormaga_pi5_bus_t *b){
    if(b)pi5_aga119_run_line(&b->chipset);
}
void frf_stormaga_pi5_run_frame(frf_stormaga_pi5_bus_t *b){
    if(b)pi5_aga119_run_frame(&b->chipset);
}
int frf_stormaga_pi5_ipl(const frf_stormaga_pi5_bus_t *b){
    /* Load the value published synchronously by AGA's ipl_changed hook.
     * Do not rely on the once-per-scanline ctx->INTF.IPL snapshot. */
    return b?__atomic_load_n(&b->chipset.ipl,__ATOMIC_RELAXED):0;
}
