#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "pi5_ciab_irq_v112.h"
#include "pi5_aga_irq_exter_v112.h"
#include "aga/chipset.h"
#include "aga/regs.h"
static unsigned pass,fail;
#define CHECK(x) do{if(x)pass++;else{fail++;printf("FAIL %d: %s\n",__LINE__,#x);}}while(0)
int main(void) {
    pi5_ciab_irq_v112_t q={0};
    pi5_ciab_irq_v112_reset(&q);
    CHECK(q.timers.latch[0]==65535u);
    CHECK(q.timers.latch[1]==65535u);
    CHECK(pi5_ciab_irq_v112_poll(&q)==0);
    uint8_t *chip=calloc(1,2097152u);
    if(!chip)return 2;
    aga_config_t cfg={0};
    aga_t *a=aga_create(chip,2097152u,&cfg);
    if(!a)return 2;
    aga_write(a,0xdff09a,0xe000,2); /* master+external IRQ level6 */
    CHECK((aga_read(a,0xdff01c,2)&(INTF_INTEN|INTF_EXTER)) ==
          (INTF_INTEN|INTF_EXTER));
    CHECK(aga_get_ipl(a)==0);
    pi5_ciab_irq_v112_write(&q,4u,2u);
    pi5_ciab_irq_v112_write(&q,5u,0u);
    pi5_ciab_irq_v112_write(&q,13u,0x81u);
    pi5_ciab_irq_v112_write(&q,14u,0x11u);
    CHECK(pi5_ciab_irq_v112_peek(&q,14u)==1u);
    CHECK(pi5_ciab_irq_v112_peek(&q,4u)==2u);
    CHECK(pi5_ciab_irq_v112_poll(&q)==0);
    pi5_cia_timers_v98_advance(&q.timers,2);
    CHECK(pi5_ciab_irq_v112_poll(&q)==0);
    pi5_cia_timers_v98_advance(&q.timers,1);
    CHECK(q.timers.underflows[0]==1);
    if(pi5_ciab_irq_v112_poll(&q))
        pi5_aga_irq_raise_exter_v112(a);
    CHECK(aga_get_ipl(a)==6);
    CHECK((aga_read(a,0xdff01e,2)&INTF_EXTER)!=0u);
    CHECK(q.events.emitted==1u);
    CHECK((pi5_ciab_irq_v112_peek(&q,13u)&0x81u)==0x81u);
    aga_write(a,0xdff09c,INTF_EXTER,2);
    CHECK(aga_get_ipl(a)==0);
    CHECK(pi5_ciab_irq_v112_poll(&q)==0);
    pi5_cia_timers_v98_advance(&q.timers,3);
    if(pi5_ciab_irq_v112_poll(&q))
        pi5_aga_irq_raise_exter_v112(a);
    CHECK(q.events.emitted==2u);
    CHECK(aga_get_ipl(a)==6);
    aga_write(a,0xdff09c,INTF_EXTER,2);
    pi5_ciab_irq_v112_write(&q,13u,1u); /* disable Timer-A mask */
    pi5_cia_timers_v98_advance(&q.timers,3u);
    CHECK(pi5_ciab_irq_v112_poll(&q)==0);
    CHECK(aga_get_ipl(a)==0);
    pi5_ciab_irq_v112_write(&q,13u,0x81u);
    if(pi5_ciab_irq_v112_poll(&q))
        pi5_aga_irq_raise_exter_v112(a);
    CHECK(aga_get_ipl(a)==6);
    CHECK(q.events.emitted==3u);
    /* original AGA external interrupt and CIA-A PORTS are distinct */
    CHECK((aga_read(a,0xdff01e,2)&INTF_PORTS)==0u);
    pi5_ciab_irq_v112_hsync(&q);
    pi5_ciab_irq_v112_hsync(&q);
    CHECK(q.lines==2u);
    CHECK(q.timers.tod[0]==2u);
    aga_destroy(a);free(chip);
    printf("Pi5 CIA-B actual underflow -> original AGA EXTER IPL6: %u PASS %u FAIL\n",pass,fail);
    return !!fail;
}
