/* SPDX-License-Identifier: GPL-2.0-only
 * Reuses PiStormAGA 1.119 core without changing a single donor chipset
 * implementation. Do NOT link old Pi3/Pi4 HVS/VC4 MMIO into Pi5.
 */
#include "bridge.h"
#include <stddef.h>
#include <stdint.h>
#include "aga/regs.h"
static void changed_ipl(void *u,int level) {
    pi5_aga119_t *b=(pi5_aga119_t*)u;
    b->ipl=level;
}
static void frame_done(void *u) {
    pi5_aga119_t *b=(pi5_aga119_t*)u;
    b->frames++;
}
static uint16_t external_read(void *u,uint32_t reg) {
    pi5_aga119_t *b=(pi5_aga119_t*)u;
    b->ext_reads++;
    switch(reg&0x1FEu) {
    case JOY0DAT: return pi5_mouse_joy0dat(&b->mouse);
    case POTGOR: return pi5_mouse_potgor(&b->mouse,0xFF00u);
    case JOY1DAT: return 0;
    case SERDATR: return 0x3000u;
    default: return 0xffffu;
    }
}
static void external_write(void *u,uint32_t reg,uint16_t value) {
    pi5_aga119_t *b=(pi5_aga119_t*)u;
    (void)reg;(void)value;
    b->ext_writes++;
}
int pi5_aga119_init(pi5_aga119_t *b,uint8_t *chipram,
                    uint32_t chip_bytes,int ntsc,int render) {
    if(!b || !chipram || chip_bytes < 524288u ||
       (chip_bytes&(chip_bytes-1u))!=0u) return -1;
    b->core=NULL;b->chipram=chipram;b->chip_bytes=chip_bytes;
    b->ipl=0;b->frames=0;b->elapsed_cck=0;
    b->ext_reads=0;b->ext_writes=0;b->ciab_prb=0xffu;b->unsupported_mmio=0;
    pi5_mouse_reset(&b->mouse);
    aga_config_t cfg={0};
    cfg.ntsc=ntsc?1:0;
    cfg.blit_immediate=0;
    cfg.render=render?1:0;
    cfg.collisions=0;
    b->core=aga_create(chipram,chip_bytes,&cfg);
    if(!b->core)return -2;
    aga_hooks_t hooks={0};
    hooks.ext_read=external_read;
    hooks.ext_write=external_write;
    hooks.ipl_changed=changed_ipl;
    hooks.frame_done=frame_done;
    hooks.user=b;
    aga_set_hooks(b->core,&hooks);
    return 0;
}
uint32_t pi5_aga119_custom_read(pi5_aga119_t *b,uint32_t addr,int size){
    if(!b || !b->core || addr<0xdff000u || addr>=0xe00000u ||
       (size!=1 && size!=2 && size!=4))return UINT32_C(0xffffffff);
    return aga_read(b->core,addr,size);
}
int pi5_aga119_custom_write(pi5_aga119_t *b,uint32_t addr,int size,uint32_t value){
    if(!b || !b->core || addr<0xdff000u || addr>=0xe00000u ||
       (size!=1 && size!=2 && size!=4))return -1;
    aga_write(b->core,addr,value,size);
    return 0;
}
void pi5_aga119_run_line(pi5_aga119_t *b){
    if(!b || !b->core)return;
    b->elapsed_cck+=(uint32_t)aga_cycles_per_line(b->core);
    aga_run_line(b->core);
}
void pi5_aga119_run_frame(pi5_aga119_t *b){
    if(!b || !b->core)return;
    const uint32_t start=(uint32_t)aga_frame_count(b->core);
    while((uint32_t)aga_frame_count(b->core)==start)
        pi5_aga119_run_line(b);
}
int pi5_aga119_insert_adf(pi5_aga119_t *b,int drive,
                          const uint8_t *bytes,uint32_t size,int wprot){
    if(!b || !b->core || !bytes)return -1;
    return aga_disk_insert(b->core,drive,bytes,size,wprot);
}
void pi5_aga119_ciab_prb(pi5_aga119_t *b,uint8_t prb) {
    if(b && b->core) {
        b->ciab_prb=prb;
        aga_disk_cia_prb(b->core,prb);
    }
}
int pi5_aga119_ciaa_pra_disk(pi5_aga119_t *b,uint8_t *bits){
    if(!b || !b->core || !bits)return 0;
    return aga_disk_cia_pra(b->core,bits);
}
int pi5_aga119_paula_pull(pi5_aga119_t *b,int16_t *out,int frames,int rate){
    if(!b || !b->core || !out || frames<=0 || frames>2048 ||
       rate<8000 || rate>192000)return -1;
    return aga_audio_pull(b->core,out,frames,rate);
}
const uint32_t *pi5_aga119_framebuffer(const pi5_aga119_t *b){
    return b&&b->core?aga_framebuffer(b->core):NULL;
}

/* Standalone Pi5 virtual chipset MMIO trap, using existing 1.119 calls.
 * Does NOT call the original Pi3/4 ps_read_8/ps_write_16 physical bus:
 * the Pi5 has no Amiga CIA bus to pass through.
 */
int pi5_aga119_trap_read(pi5_aga119_t *b,uint64_t far,int size,uint64_t *value) {
    if(!b || !b->core || !value)return 0;
    if(far>=UINT64_C(0xdff000) && far<UINT64_C(0xe00000) &&
       (size==1 || size==2 || size==4) && far+(uint64_t)size<=UINT64_C(0xe00000)) {
        *value=aga_read(b->core,(uint32_t)far,size);
        return 1;
    }
    if(far==UINT64_C(0xbfd100) && size==1) {
        *value=b->ciab_prb;return 1;
    }
    /* The source's CIA-A port interface is a bounded floppy-status
     * override, NOT a complete CIA-A implementation. The real CIA's
     * remaining bits will need a virtual CIA port/timer/keyboard backend.
     * Until then the floppy status bits alone are exposed, and ONLY
     * while a donor virtual drive is actually selected.
     */
    if((far==UINT64_C(0xbfe001) && size==1) ||
       (far==UINT64_C(0xbfe000) && size==2)) {
        uint8_t disk_bits=0;
        if(!aga_disk_cia_pra(b->core,&disk_bits)) {
            b->unsupported_mmio++;return 0;
        }
        uint8_t pra=(uint8_t)(0xc3u | (disk_bits&0x3cu));
        pra=pi5_mouse_ciaa_pra(&b->mouse,pra);
        *value=(size==1)?(uint64_t)pra:(uint64_t)(0xff00u|pra);
        return 1;
    }
    b->unsupported_mmio++;
    return 0;
}
int pi5_aga119_trap_write(pi5_aga119_t *b,uint64_t far,int size,uint64_t value) {
    if(!b || !b->core)return 0;
    if(far>=UINT64_C(0xdff000) && far<UINT64_C(0xe00000) &&
       (size==1 || size==2 || size==4) &&
       far+(uint64_t)size<=UINT64_C(0xe00000)) {
        aga_write(b->core,(uint32_t)far,(uint32_t)value,size);
        return 1;
    }
    if(far==UINT64_C(0xbfd100) && (size==1 || size==2)) {
        const uint8_t prb=(size==1)?(uint8_t)value:(uint8_t)(value>>8);
        pi5_aga119_ciab_prb(b,prb);
        return 1;
    }
    b->unsupported_mmio++;
    return 0;
}

/* Feed ONLY actual USB HID boot-mouse reports. RP1 xHCI controller
 * enumeration is separate, and synthetic movement is never injected.
 */
int pi5_aga119_hid_mouse(pi5_aga119_t *b,const uint8_t *report,uint32_t length){
    if(!b || !b->core)return -1;
    return pi5_mouse_boot_report(&b->mouse,report,length);
}
uint16_t pi5_aga119_mouse_joy0dat(const pi5_aga119_t *b){
    return b?pi5_mouse_joy0dat(&b->mouse):0u;
}
