#include "pi5_cia_timers_v98.h"
#include <stdio.h>
static unsigned tests,failed;
#define TEST(e) do{tests++;if(!(e)){failed++;printf("FAIL %d: %s\\n",__LINE__,#e);}}while(0)
int main(void) {
 pi5_cia_timers_v98_t c;pi5_cia_timers_v98_reset(&c);
 TEST(pi5_cia_timers_v98_peek(&c,5)==255u);
 pi5_cia_timers_v98_write(&c,4,0u);pi5_cia_timers_v98_write(&c,5,0x80u);
 pi5_cia_timers_v98_write(&c,14,0x11u);
 TEST(pi5_cia_timers_v98_peek(&c,5)==0x80u);
 pi5_cia_timers_v98_advance(&c,1u);
 TEST(pi5_cia_timers_v98_peek(&c,5)==0x7fu);
 pi5_cia_timers_v98_advance(&c,32768u);
 TEST(c.underflows[0]==1u && c.count[0]==0x8000u);
 TEST((c.icr_pending&1u)!=0u && (c.icr_mask&1u)==0u);
 pi5_cia_timers_v98_write(&c,13,0x81u);
 TEST((pi5_cia_timers_v98_peek(&c,13)&0x80u)!=0);
 pi5_cia_timers_v98_write(&c,14,0x08u);TEST((c.control[0]&1u)==0);
 pi5_cia_timers_v98_reset(&c);
 pi5_cia_timers_v98_write(&c,4,3u);pi5_cia_timers_v98_write(&c,5,0u);
 pi5_cia_timers_v98_write(&c,14,0x09u);
 pi5_cia_timers_v98_advance(&c,4u);
 TEST(c.underflows[0]==1u && (c.control[0]&1u)==0);
 pi5_cia_timers_v98_reset(&c);
 pi5_cia_timers_v98_write(&c,6,1u);pi5_cia_timers_v98_write(&c,7,0u);
 pi5_cia_timers_v98_write(&c,15,0x41u);
 pi5_cia_timers_v98_write(&c,4,1u);pi5_cia_timers_v98_write(&c,5,0u);
 pi5_cia_timers_v98_write(&c,14,0x01u);
 pi5_cia_timers_v98_advance(&c,4u);
 TEST(c.underflows[0]==2u && c.underflows[1]==1u);
 pi5_cia_timers_v98_reset(&c);
 pi5_cia_timers_v98_frames(&c,5u);
 TEST(pi5_cia_timers_v98_peek(&c,8)==5u);
 pi5_cia_timers_v98_frames(&c,50u);
 TEST(pi5_cia_timers_v98_peek(&c,8)==50u && pi5_cia_timers_v98_peek(&c,9)==0u);
 pi5_cia_timers_v98_reset(&c);
 pi5_cia_timers_v98_write(&c,4,0u);pi5_cia_timers_v98_write(&c,5,0x80u);
 pi5_cia_timers_v98_write(&c,14,0x01u);
 pi5_cia_timers_v98_sync(&c,1000000u,1000000u);
 pi5_cia_timers_v98_sync(&c,1000002u,1000000u);
 TEST((pi5_cia_timers_v98_peek(&c,5)&0x80u)==0);
 pi5_cia_timers_v98_reset(&c);
 pi5_cia_timers_v98_write(&c,14,0x08u); /* one-shot STOP */
 pi5_cia_timers_v98_write(&c,4,0xffu);
 pi5_cia_timers_v98_write(&c,5,0xffu); /* SAME value, MUST start */
 TEST((pi5_cia_timers_v98_peek(&c,14)&1u)==1u);
 pi5_cia_timers_v98_advance(&c,32768u);
 TEST((pi5_cia_timers_v98_peek(&c,5)&0x80u)==0);
 pi5_cia_timers_v98_advance(&c,32768u);
 TEST((c.control[0]&1u)==0u && c.underflows[0]==1u);
 pi5_cia_timers_v98_reset(&c);
 pi5_cia_timers_v98_write(&c,10,0);
 pi5_cia_timers_v98_write(&c,9,0);
 pi5_cia_timers_v98_write(&c,8,0xfeu);
 pi5_cia_timers_v98_frames(&c,4u);
 TEST(pi5_cia_timers_v98_peek(&c,8)==2u &&
      pi5_cia_timers_v98_peek(&c,9)==1u);
 printf("CIA Timer v98: %u passed, %u failed\\n",tests-failed,failed);return !!failed;
}
