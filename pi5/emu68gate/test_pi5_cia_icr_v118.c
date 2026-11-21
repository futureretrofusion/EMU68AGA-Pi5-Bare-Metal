#include <stdio.h>
#include "pi5_cia_timers_v98.h"
extern uint8_t pi5_cia_timers_v118_read(pi5_cia_timers_v98_t*,unsigned);
#define CHK(x) do{if(x)pass++;else{fail++;printf("FAIL %d: %s\n",__LINE__,#x);}}while(0)
int main(void) {
 unsigned pass=0,fail=0;
 pi5_cia_timers_v98_t c;
 pi5_cia_timers_v98_reset(&c);
 c.icr_mask=3u;c.icr_pending=3u;
 CHK(pi5_cia_timers_v98_peek(&c,13u)==0x83u);
 CHK(c.icr_pending==3u); /* diagnostic peek MUST NOT acknowledge */
 CHK(pi5_cia_timers_v118_read(&c,13u)==0x83u);
 CHK(c.icr_pending==0u && c.icr_mask==3u);
 CHK(pi5_cia_timers_v118_read(&c,13u)==0u);
 c.icr_pending=2u;c.icr_mask=1u;
 CHK(pi5_cia_timers_v118_read(&c,13u)==2u);
 CHK(c.icr_pending==0u);
 pi5_cia_timers_v98_write(&c,13u,0x82u);
 CHK(c.icr_mask==3u);
 c.icr_pending=1u;
 CHK(pi5_cia_timers_v118_read(&c,14u)==c.control[0]);
 CHK(c.icr_pending==1u); /* only ICR clears pending */
 printf("Pi5 v118 real CIA read-to-clear ICR: %u PASS %u FAIL\n",pass,fail);
 return fail!=0;
}
