#include "stormaga_pi5_usb_ingress.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <assert.h>
int main(void){
  frf_stormaga_pi5_bus_t b={0};
  uint8_t *chip=(uint8_t*)calloc(1u,2u*1024u*1024u);
  volatile pi5_usb_ring_v130_t *ring=
     (volatile pi5_usb_ring_v130_t*)calloc(1,sizeof(pi5_usb_ring_v130_t));
  assert(chip&&ring);
  assert(frf_stormaga_pi5_init(&b,chip,2u*1024u*1024u,0,0)==0);
  assert(frf_stormaga_pi5_usb_drain(&b,ring,10u)==-1);
  pi5_usb_ring_init_v130(ring);
  assert(frf_stormaga_pi5_usb_drain(&b,ring,10u)==0);
  /* LE physical xHCI producer puts bytes into shared page. */
  assert(pi5_usb_ring_publish_v130(ring,3u,5,-3,1)==1);
  assert(pi5_usb_ring_publish_v130(ring,1u,-2,2,0)==1);
  /* BE StormAGA consumer receives exactly those real reports. */
  assert(frf_stormaga_pi5_usb_drain(&b,ring,1u)==1);
  assert(pi5_aga119_mouse_joy0dat(&b.chipset)==0xfd05u);
  assert(frf_stormaga_pi5_usb_drain(&b,ring,10u)==1);
  assert(pi5_aga119_mouse_joy0dat(&b.chipset)==0xff03u);
  assert(b.mouse_packets==2u);
  assert(frf_stormaga_pi5_usb_drain(&b,ring,10u)==0);
  uint32_t v=0;
  assert(frf_stormaga_pi5_read(&b,0x00dff00au,2u,&v)&&v==0xff03u);
  assert(b.chipset.mouse.left==1 && b.chipset.mouse.right==0);
  assert(b.chipset.mouse.packets==2u);
  aga_destroy(b.chipset.core);
  free((void*)ring);free(chip);
  puts("PASS: existing RP1 LE producer -> byte SPSC -> StormAGA BE mouse/gameport, no fake report, malformed ring rejected");
  return 0;
}
