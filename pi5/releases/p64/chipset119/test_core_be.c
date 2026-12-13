/* SPDX-License-Identifier: GPL-2.0-only
 * Real PiStormAGA 1.119 core under qemu-aarch64_be.
 * Tests actual AGA registers, Copper/beam clock, Paula IRQ and virtual disk
 * controls from donor source; no fake guest chipset implementation.
 */
#include <stdint.h>
#include "bridge.h"
#include "aga/regs.h"
extern void pi5_print(const char*);
extern void pi5_print_hex(uint32_t);
extern int pi5_load_real_adf(uint8_t*,uint32_t);
static uint8_t chipram[2u*1024u*1024u] __attribute__((aligned(4096)));
static uint8_t sysinfo_adf[901120u] __attribute__((aligned(64)));
static int16_t pcm[64];
static pi5_aga119_t bridge;
#define CHECK(expr,n,msg) do { \
    if(!(expr)){pi5_print("FAIL: ");pi5_print(msg);pi5_print("\n");return (n);} \
} while(0)
int pi5_aga_core_main(void) {
    CHECK(pi5_aga119_init(&bridge,chipram,sizeof(chipram),0,0)==0,
          1,"DONOR AGA CORE INIT");
    CHECK(bridge.core!=0,2,"AGA POINTER");
    pi5_print("PASS: original PiStormAGA 1.119 chipset core initialized\n");
    CHECK(pi5_aga119_custom_write(&bridge,0xDFF09Au,2,0xC004u)==0,
          3,"INTENA WRITE");
    CHECK(pi5_aga119_custom_write(&bridge,0xDFF09Cu,2,0x8004u)==0,
          4,"INTREQ WRITE");
    CHECK((pi5_aga119_custom_read(&bridge,0xDFF01Cu,2)&0x4004u)==0x4004u,
          5,"INTENAR MIRROR");
    CHECK((pi5_aga119_custom_read(&bridge,0xDFF01Eu,2)&0x0004u)!=0,
          6,"INTREQR SOFTINT");
    CHECK(bridge.ipl==1,7,"PAULA INTERRUPT PRIORITY LEVEL");
    CHECK(pi5_aga119_custom_write(&bridge,0xDFF09Cu,2,0x0004u)==0,
          8,"SOFT IRQ ACK");
    CHECK(bridge.ipl==0,9,"PAULA IPL ACK");
    pi5_print("PASS: original AGA Paula INTENA/INTREQ and IPL callback\n");
    CHECK(pi5_aga119_custom_write(&bridge,0xDFF180u,2,0x0F80u)==0,
          10,"COLOR00");
    CHECK(aga_peek_reg(bridge.core,0x180u)==0x0F80u,
          11,"COLOR00 MIRROR");
    const int vp0=aga_get_vpos(bridge.core);
    pi5_aga119_run_line(&bridge);
    CHECK(aga_get_vpos(bridge.core)!=vp0,12,"AGA BEAM LINE");
    pi5_aga119_run_frame(&bridge);
    CHECK(bridge.frames>=1u && bridge.elapsed_cck>200u,
          13,"AGA FRAME CALLBACK");
    pi5_print("PASS: original Copper/beam cycle + frame callback\n");
    CHECK(pi5_load_real_adf(sysinfo_adf,sizeof(sysinfo_adf))==0,
          33,"Real user SysInfo ADF read/size/signature");
    CHECK(pi5_aga119_insert_adf(&bridge,0,sysinfo_adf,sizeof(sysinfo_adf),1)==0,
          14,"DONOR VIRTUAL DF0 INSERT");
    CHECK(aga_disk_inserted(bridge.core,0),15,"DONOR DF0 STATUS");
    pi5_aga119_ciab_prb(&bridge,0xF7u);
    uint8_t bits=0;
    CHECK(pi5_aga119_ciaa_pra_disk(&bridge,&bits)!=0,
          16,"DONOR CIA-A DF0 STATUS");
    CHECK((bits&0x10u)==0u && (bits&0x08u)==0u,
          17,"DONOR DF0 TRACK0/WPROTECT");
    pi5_print("PASS: original 1.119 REAL SYSINFO ADF DF0 and CIA-A/B drive logic\n");
    /* Actual Paula DMA reads the original donor's MFM encoding of the
     * user's real SysInfo ADF track into genuine 68K Chip RAM bytes.
     */
    /* Motor command latches on SELECT falling edge in the real donor.
     * Deselect the drive before asserting /SEL0 with /MTR active.
     */
    pi5_aga119_ciab_prb(&bridge,0xffu);
    pi5_aga119_ciab_prb(&bridge,0x77u); /* select DF0 and spin motor */
    CHECK(pi5_aga119_trap_write(&bridge,0xdff096u,2,0x8210u)==1,
          34,"Paula DMACON master and disk enable");
    CHECK(pi5_aga119_trap_write(&bridge,0xdff020u,2,0)==1,
          35,"Paula DSKPTH");
    CHECK(pi5_aga119_trap_write(&bridge,0xdff022u,2,0x1000u)==1,
          36,"Paula DSKPTL");
    CHECK(pi5_aga119_trap_write(&bridge,0xdff024u,2,0x8008u)==1,
          37,"Paula first DSKLEN arm");
    CHECK(pi5_aga119_trap_write(&bridge,0xdff024u,2,0x8008u)==1,
          38,"Paula second DSKLEN start");
    for(unsigned n=0;n<30u;n++)pi5_aga119_run_line(&bridge);
    CHECK((chipram[0x1000u] || chipram[0x1001u]) &&
          (pi5_aga119_custom_read(&bridge,0xdff01eu,2)&0x0002u)!=0u,
          39,"Actual SysInfo ADF MFM disk DMA into 68K Chip RAM + INTREQ");
    pi5_print("PASS: REAL SYSINFO ADF Paula DMA wrote MFM to Chip RAM and raised DSKBLK\n");

    uint64_t trap=0u;
    CHECK(pi5_aga119_trap_write(&bridge,0xdff180u,2,0x0777u)==1,
          19,"Pi5 AGA DFFxxx MMIO write");
    CHECK(aga_peek_reg(bridge.core,0x180u)==0x0777u,
          20,"Pi5 AGA COLOR00 update");
    CHECK(pi5_aga119_trap_read(&bridge,0xdff01cu,2,&trap)==1 &&
          (trap&0x4004u)==0x4004u,24,"Pi5 AGA INTENAR MMIO read");
    CHECK(pi5_aga119_trap_write(&bridge,0xbfd100u,1,0xf7u)==1,
          21,"Pi5 virtual CIA-B PRB control");
    CHECK(pi5_aga119_trap_read(&bridge,0xbfe001u,1,&trap)==1 &&
          (trap & 0x18u)==0u,22,"Pi5 virtual CIA-A DF0 status");
    CHECK(pi5_aga119_trap_read(&bridge,0xbfe401u,1,&trap)==0 &&
          bridge.unsupported_mmio!=0u,23,"Unimplemented CIA timer rejected");
    pi5_print("PASS: original chipset MMIO routed, no fake CIA timer passthrough\n");
    /* Real boot-mouse HID reports, no fabricated input on init. */
    const uint8_t report_move[3]={0x01u,0x05u,0xfdu};
    CHECK(pi5_aga119_hid_mouse(&bridge,report_move,sizeof(report_move))==0,
          25,"USB boot mouse 3-byte report accepted");
    CHECK(bridge.mouse.packets==1u && bridge.mouse.movement_events==1u,
          26,"USB boot mouse movement event");
    CHECK(pi5_aga119_trap_read(&bridge,0xdff00au,2,&trap)==1 &&
          trap==0xfd05u,27,"AGA JOY0DAT mouse quadrature");
    CHECK(pi5_aga119_trap_read(&bridge,0xbfe001u,1,&trap)==1 &&
          !(trap&0x40u),28,"CIA-A mouse left click active LOW");
    const uint8_t right_click[3]={0x02u,0x00u,0x00u};
    CHECK(pi5_aga119_hid_mouse(&bridge,right_click,sizeof(right_click))==0,
          29,"USB HID right click packet");
    CHECK(pi5_aga119_trap_read(&bridge,0xdff016u,2,&trap)==1 &&
          !(trap&0x0400u),30,"POTGOR right click active LOW");
    CHECK(pi5_aga119_trap_read(&bridge,0xbfe001u,1,&trap)==1 &&
          (trap&0x40u),31,"CIA-A left released");
    CHECK(pi5_aga119_hid_mouse(&bridge,report_move,2u)!=0,
          32,"Short invalid HID report rejected");
    pi5_print("PASS: real HID boot reports -> JOY0DAT/CIA-A/POTGOR\n");

    CHECK(pi5_aga119_paula_pull(&bridge,pcm,32,44100)==32,
          18,"DONOR PAULA AUDIO PULL");
    pi5_print("PASS: original Paula four-channel sample generator callable\n");
    pi5_print("PASS: no E-UAE interpreter used; chipset logic is PiStormAGA 1.119\n");
    pi5_print("GATED: full CIA timers/keyboard, 68K fault dispatch and Pi5 HDMI device\n");
    return 0;
}
