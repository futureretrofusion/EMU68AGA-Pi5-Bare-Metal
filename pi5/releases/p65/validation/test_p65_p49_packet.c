#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "frf_pi5_p49_screen_switch.h"
#include "frf_pi5_p65_display_owner.h"
static void set_packet(uint8_t b[28],uint32_t flag){
 memset(b,0,28);
 frf_p44_wr32(b,28);
 frf_p44_wr32(b+8,0x40003u);
 frf_p44_wr32(b+12,4);
 frf_p44_wr32(b+20,flag);
}
int main(void){
 frf_p61_owner_t os={0};
 frf_p65_owner_t sw={0};
 frf_p61_commit_rtg(&os);
 uint8_t b[28];unsigned owner=0, seq=0;
 set_packet(b,0x01000000u);
 assert(frf_p49_screen_switch(b,28,&owner) && owner==1u);
 assert(frf_p44_rd32(b+4)==0x80000000u);
 assert(frf_p44_rd32(b+16)==0x80000004u);
 uint64_t pair=(((uint64_t)(++seq))<<32)|owner;
 unsigned published_seq=(unsigned)(pair>>32);
 unsigned published_owner=(unsigned)(pair&3u);
 assert(frf_p65_choose(&sw,&os,1,0,0,published_owner,published_seq,0)==1);
 frf_p61_commit_native(&os);
 for(int i=0;i<1000;i++)
  assert(frf_p65_choose(&sw,&os,1,0,0,published_owner,published_seq,0)==1);
 set_packet(b,0u);
 assert(frf_p49_screen_switch(b,28,&owner) && owner==2u);
 pair=((uint64_t)(++seq)<<32)|owner;
 assert(frf_p65_choose(&sw,&os,1,0,0,(unsigned)pair,(unsigned)(pair>>32),0)==0);
 frf_p61_commit_rtg(&os);
 assert(frf_p65_choose(&sw,&os,1,0,0,(unsigned)pair,(unsigned)(pair>>32),0)==0);
 set_packet(b,2u);
 assert(!frf_p49_screen_switch(b,28,&owner));
 assert(frf_p65_choose(&sw,&os,1,0,0,(unsigned)pair,(unsigned)(pair>>32),0)==0);
 puts("PASS original 68k VideoCore.card SetSwitch request -> atomically paired P65 native ownership -> blank game -> RTG restore; malformed ignored");
}
