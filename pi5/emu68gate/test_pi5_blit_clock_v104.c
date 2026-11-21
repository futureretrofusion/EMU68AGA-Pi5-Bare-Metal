#include <stdint.h>
#include <stdio.h>
#include "pi5_blit_clock_v104.h"
static unsigned good,bad;
#define CHECK(x) do{if(x)good++;else {bad++;printf("FAILED line %d: %s\n",__LINE__,#x);}}while(0)
int main(void){
 pi5_blit_clock_v104_t t={0};
 const uint64_t freq=UINT64_C(54000000);
 const uint32_t perline=227u;
 const uint64_t delay=pi5_blit_min_delay_v104(freq,perline);
 CHECK(delay>=974u && delay<=975u);
 CHECK(pi5_blit_ready_v104(&t,0,10000,freq,perline)==0);
 CHECK(!t.armed && t.started==0u);
 pi5_blit_note_start_v104(&t,11000);
 CHECK(t.armed && t.started==1u);
 CHECK(pi5_blit_ready_v104(&t,1,11000,freq,perline)==0);
 CHECK(pi5_blit_ready_v104(&t,1,11000+delay-1u,freq,perline)==0);
 CHECK(pi5_blit_ready_v104(&t,1,11000+delay,freq,perline)==1);
 CHECK(!t.armed && t.completed==1u);
 CHECK(pi5_blit_ready_v104(&t,0,20000,freq,perline)==0);
 CHECK(pi5_blit_ready_v104(&t,1,20000,freq,perline)==0);
 CHECK(t.started==2u && t.armed);
 CHECK(pi5_blit_ready_v104(&t,1,20000+delay,freq,perline)==1);
 CHECK(t.completed==2u);
 pi5_blit_note_start_v104(&t,30000);
 pi5_blit_note_start_v104(&t,30010); /* new BLTSIZE restarts hold */
 CHECK(t.started==4u);
 CHECK(pi5_blit_ready_v104(&t,1,30000+delay,freq,perline)==0);
 CHECK(pi5_blit_ready_v104(&t,1,30010+delay,freq,perline)==1);
 CHECK(pi5_blit_min_delay_v104(freq,228)>=1u);
 CHECK(pi5_blit_min_delay_v104(freq,0)==1u);
 printf("Pi5 blitter wall-clock scheduler: %u PASS / %u FAIL; min delay %llu cnt ticks\n",good,bad,(unsigned long long)delay);
 return !!bad;
}
