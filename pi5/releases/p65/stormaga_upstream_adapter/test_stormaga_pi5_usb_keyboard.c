#include "stormaga_pi5_usb_ingress.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct {int ready;uint8_t accepted[8];unsigned n;} sink_t;
static int take(void *ctx,uint8_t raw){
  sink_t *s=(sink_t*)ctx;
  if(!s->ready)return 0;
  assert(s->n<8);s->accepted[s->n++]=raw;return 1;
}
int main(void){
  pi5_usb_ring_v130_t *r=(pi5_usb_ring_v130_t*)calloc(1,sizeof(*r));
  assert(r);
  pi5_usb_ring_init_v130(r);
  pi5_kbd_state203 k={0};
  uint8_t keydown[8]={0,0,4,0,0,0,0,0}; /* HID 'a' */
  assert(pi5_kbd_report203(r,&k,keydown,8)==1);
  sink_t s={0};
  assert(frf_stormaga_pi5_usb_drain_keys(r,take,&s,8)==0);
  assert(r->b[KBD_TAIL203]==0 && r->b[KBD_HEAD203]==1);
  s.ready=1;
  assert(frf_stormaga_pi5_usb_drain_keys(r,take,&s,8)==1);
  assert(s.n==1 && s.accepted[0]==0x20);
  uint8_t keyup[8]={0};
  assert(pi5_kbd_report203(r,&k,keyup,8)==1);
  assert(frf_stormaga_pi5_usb_drain_keys(r,take,&s,8)==1);
  assert(s.n==2 && s.accepted[1]==0xa0);
  assert(frf_stormaga_pi5_usb_drain_keys(r,take,&s,8)==0);
  free(r);
  puts("PASS: RP1 keyboard HID -> existing Amiga raw-key SPSC -> CIA handshake-aware sink, keydown/up retained");
  return 0;
}
