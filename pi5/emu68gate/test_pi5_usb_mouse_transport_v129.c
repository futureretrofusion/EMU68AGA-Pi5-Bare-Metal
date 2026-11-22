/* Pure x86 host + BE QEMU compatible physical-HID wire contract. */
#include "pi5_usb_mouse_transport_v129.h"
#include <stdio.h>
#include <stdint.h>
static unsigned pass,fail;
#define CK(x) do{if(x)pass++;else{fail++;printf("FAIL L%d %s\n",__LINE__,#x);}}while(0)
int main(void){
 pi5_mouse_wire_v129_t wire={0};
 uint32_t readseq=0;
 pi5_mouse_event_v129_t e={0};
 uint8_t a[]={1u,250u,8u}; /* left pressed dx=-6 dy=+8 */
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)==0);
 CK(pi5_mouse_wire_publish_v129(&wire,1,a,3u,0)==0);
 CK(wire.bytes[4]==0 && wire.bytes[7]==1);
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)==1);
 CK(e.sequence==1 && e.buttons==1 && e.dx==-6 && e.dy==8 && e.wheel==0);
 CK(readseq==1);
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)==0);
 uint8_t b[]={2u,7u,252u,254u}; /* right, dx+7 dy-4 wheel -2 */
 CK(pi5_mouse_wire_publish_v129(&wire,2,b,4u,11)==0);
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)==1);
 CK(e.sequence==2 && e.buttons==2 && e.dx==7 && e.dy==-4 && e.wheel==-2);
 CK(wire.bytes[4]==0 && wire.bytes[7]==2);
 CK(pi5_mouse_wire_publish_v129(&wire,0,b,4,0)<0);
 CK(pi5_mouse_wire_publish_v129(&wire,3,b,2,0)<0);
 uint8_t illegal[]={0x80u,0u,0u};
 CK(pi5_mouse_wire_publish_v129(&wire,3,illegal,3,0)<0);
 CK(pi5_mouse_wire_publish_v129(&wire,3,0,3,0)<0);
 CK(pi5_mouse_wire_publish_v129(0,3,b,4,0)<0);
 CK(pi5_mouse_wire_consume_v129(0,&readseq,&e)<0);
 CK(pi5_mouse_wire_consume_v129(&wire,0,&e)<0);
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,0)<0);
 CK(pi5_mouse_wire_publish_v129(&wire,3,a,3,0)==0);
 wire.bytes[12]^=0x01;
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)<0); /* corrupt CRC */
 wire.bytes[12]^=0x01; 
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)==1);
 CK(e.sequence==3 && readseq==3);
 wire.bytes[2]=2u;
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)<0);
 wire.bytes[2]=1u;
 wire.bytes[0]=0u;
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)==0);
 CK(pi5_mouse_wire_publish_v129(&wire,4,a,3,0)==0);
 CK(pi5_mouse_wire_consume_v129(&wire,&readseq,&e)==1);
 CK(e.buttons==1 && readseq==4);
 printf("Pi5 LE/RP1 -> BE/EMU68 true HID mouse wire: %u PASS / %u FAIL\n",pass,fail);
 return !!fail;
}
