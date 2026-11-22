/* FRF EMU68AGA Pi5 v130: real producer-to-guest mouse event FIFO.
 * Exact same source compiled on LE x86 Linux & native BE A64 QEMU. */
#include "pi5_usb_ring_v130.h"
#include <stdio.h>
static pi5_usb_ring_v130_t ring;
static unsigned ok,bad;
#define CHECK(x) do{if(x)ok++;else{bad++;printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
int main(void){
  pi5_usb_mouse_v130_t ev={0};
  CHECK(!pi5_usb_ring_ready_v130(&ring));
  CHECK(pi5_usb_ring_take_v130(&ring,&ev)<0);
  pi5_usb_ring_init_v130(&ring);
  CHECK(pi5_usb_ring_ready_v130(&ring));
  CHECK(pi5_usb_ring_take_v130(&ring,&ev)==0);
  CHECK(pi5_usb_ring_publish_v130(&ring,1u,-7,12,0)==1);
  CHECK(pi5_usb_ring_publish_v130(&ring,3u,4,-5,-2)==1);
  CHECK(pi5_usb_ring_take_v130(&ring,&ev)==1);
  CHECK(ev.buttons==1u && ev.dx==-7 && ev.dy==12 && ev.wheel==0);
  CHECK(pi5_usb_ring_take_v130(&ring,&ev)==1);
  CHECK(ev.buttons==3u && ev.dx==4 && ev.dy==-5 && ev.wheel==-2);
  CHECK(pi5_usb_ring_take_v130(&ring,&ev)==0);
  CHECK(pi5_usb_ring_publish_v130(&ring,0x80,0,0,0)<0);
  for(unsigned i=0;i<127u;i++)
    CHECK(pi5_usb_ring_publish_v130(&ring,(uint8_t)(i%8),1,-1,0)==1);
  CHECK(pi5_usb_ring_publish_v130(&ring,0,7,7,0)==0);
  CHECK(ring.b[11]==1u);
  for(unsigned i=0;i<127u;i++){
    CHECK(pi5_usb_ring_take_v130(&ring,&ev)==1);
    CHECK(ev.buttons==i%8u && ev.dx==1 && ev.dy==-1);
  }
  CHECK(pi5_usb_ring_take_v130(&ring,&ev)==0);
  for(unsigned i=0;i<4096u;i++){
    CHECK(pi5_usb_ring_publish_v130(&ring,(uint8_t)(i%8),-13,17,1)==1);
    CHECK(pi5_usb_ring_take_v130(&ring,&ev)==1);
    CHECK(ev.buttons==(i%8u)&&ev.dx==-13&&ev.dy==17&&ev.wheel==1);
  }
  CHECK(ring.b[0]==ring.b[1]);
  CHECK(pi5_usb_ring_publish_v130(&ring,1u,11,22,0)==1);
  ring.b[PI5_USB_RING_OFFSET+((ring.b[1]&127u)*8u)+5u]^=0x55u;
  CHECK(pi5_usb_ring_take_v130(&ring,&ev)==-1);
  CHECK(pi5_usb_ring_take_v130(&ring,&ev)==0);
  CHECK(ring.b[10]==1u);
  pi5_usb_ring_init_v130(&ring);
  CHECK(ring.b[0]==0 && ring.b[1]==0 && ring.b[10]==0 && ring.b[11]==0);
  printf("PASS Pi5 native dualcore LE->BE mouse FIFO: %u checks, %u failures\n",ok,bad);
  return !!bad;
}
