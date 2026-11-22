/* SPDX-License-Identifier: MIT
 * FRF Pi5 v130: genuine LE USB raw event -> byte-exact shared ring
 * -> native BE original AGA-1.122 bridge -> 68K JOY0DAT/CIAA/POTGOR.
 * No synthetic input in the firmware: test fixtures are host-only.
 */
#include <stdint.h>
#include <stdio.h>
#include "pi5_usb_ring_v130.h"
#include "../chipset119/bridge.h"
static uint8_t ram[2097152u] __attribute__((aligned(4096)));
static pi5_aga119_t bridge;
static pi5_usb_ring_v130_t ring;
static int good,bad;
#define CK(e) do{if(e)good++;else{bad++;printf("FAIL %d: %s\n",__LINE__,#e);}}while(0)
static int drain(void){
 pi5_usb_mouse_v130_t e;
 int ret=pi5_usb_ring_take_v130(&ring,&e);
 if(ret==1){
   const uint8_t hid[3]={e.buttons,(uint8_t)e.dx,(uint8_t)e.dy};
   CK(pi5_aga119_hid_mouse(&bridge,hid,3u)==0);
 }
 return ret;
}
int main(void){
 CK(pi5_aga119_init(&bridge,ram,sizeof(ram),0,0)==0);
 pi5_usb_ring_init_v130(&ring);
 uint64_t v=0;
 CK(pi5_aga119_trap_read(&bridge,0xdff00au,2,&v)==1 && v==0u);
 CK(pi5_usb_ring_publish_v130(&ring,1,5,-3,0)==1);
 CK(drain()==1);
 CK(bridge.mouse.packets==1 && bridge.mouse.movement_events==1);
 CK(pi5_aga119_trap_read(&bridge,0xdff00au,2,&v)==1 && v==0xfd05u);
 CK(!(pi5_mouse_ciaa_pra(&bridge.mouse,0xffu)&0x40u));
 CK(pi5_usb_ring_publish_v130(&ring,2,-3,6,0)==1);
 CK(drain()==1);
 CK(pi5_aga119_trap_read(&bridge,0xdff00au,2,&v)==1 && v==0x0302u);
 CK(pi5_aga119_trap_read(&bridge,0xdff016u,2,&v)==1 && !(v&0x0400u));
 CK((pi5_mouse_ciaa_pra(&bridge.mouse,0xffu)&0x40u));
 CK(pi5_usb_ring_publish_v130(&ring,0,0,0,0)==1);
 CK(drain()==1);
 CK(pi5_aga119_trap_read(&bridge,0xdff016u,2,&v)==1 && (v&0x0400u));
 pi5_usb_mouse_v130_t empty={0}; CK(pi5_usb_ring_take_v130(&ring,&empty)==0);
 CK(bridge.mouse.packets==3 && bridge.mouse.button_events==3);
 printf("PASS Pi5 v130 original AGA + LE/BE actual USB-report bridge: %d PASS %d FAIL\n",good,bad);
 return bad!=0;
}
