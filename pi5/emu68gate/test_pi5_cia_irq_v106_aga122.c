#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "aga/chipset.h"
#include "aga/regs.h"
#include "../chipset122/core/src/internal.h"
#include "pi5_cia_timers_v98.h"
#include "pi5_cia_irq_v106.h"
static unsigned passed,failed;
#define CHECK(x) do{if(x)passed++;else{failed++;printf("FAIL %d: %s\n",__LINE__,#x);}}while(0)
int main(void) {
    pi5_cia_timers_v98_t cia;
    pi5_cia_irq_v106_t irq={0};
    pi5_cia_timers_v98_reset(&cia);
    uint8_t*chip=calloc(1,2097152u);
    if(!chip)return 2;
    aga_config_t cfg={0};cfg.blit_immediate=0;
    aga_t*a=aga_create(chip,2097152u,&cfg);
    if(!a){free(chip);return 2;}
    CHECK(pi5_cia_irq_v106_poll(&irq,&cia)==0);
    CHECK((aga_read(a,0xdff01eu,2)&INTF_PORTS)==0);
    aga_write(a,0xdff09au,0xc008u,2); /* enable master and PORTS */
    CHECK((aga_read(a,0xdff01cu,2)&(INTF_INTEN|INTF_PORTS))==
          (INTF_INTEN|INTF_PORTS));
    pi5_cia_timers_v98_write(&cia,4,2u);
    pi5_cia_timers_v98_write(&cia,5,0u);
    pi5_cia_timers_v98_write(&cia,13,0x81u); /* enable CIA Timer A IRQ */
    pi5_cia_timers_v98_write(&cia,14,0x01u); /* continuous Timer A */
    CHECK(pi5_cia_irq_v106_poll(&irq,&cia)==0);
    pi5_cia_timers_v98_advance(&cia,3u);
    CHECK(cia.underflows[0]==1u);
    if(pi5_cia_irq_v106_poll(&irq,&cia))
        aga_intreq_set(a,INTF_PORTS);
    CHECK((aga_read(a,0xdff01eu,2)&INTF_PORTS)!=0u);
    CHECK(aga_get_ipl(a)==2);
    CHECK(pi5_cia_irq_v106_poll(&irq,&cia)==0); /* no fake repeats */
    aga_write(a,0xdff09cu,INTF_PORTS,2); /* guest interrupt ACK */
    CHECK((aga_read(a,0xdff01eu,2)&INTF_PORTS)==0);
    CHECK(aga_get_ipl(a)==0);
    pi5_cia_timers_v98_advance(&cia,3u);
    if(pi5_cia_irq_v106_poll(&irq,&cia))
        aga_intreq_set(a,INTF_PORTS);
    CHECK(aga_get_ipl(a)==2);
    CHECK(irq.emitted==2u);
    aga_write(a,0xdff09cu,INTF_PORTS,2);
    pi5_cia_timers_v98_write(&cia,13,0x01u); /* mask off */
    pi5_cia_timers_v98_advance(&cia,3u);
    CHECK(pi5_cia_irq_v106_poll(&irq,&cia)==0);
    CHECK(aga_get_ipl(a)==0);
    pi5_cia_timers_v98_write(&cia,13,0x81u); /* pending level now enabled */
    if(pi5_cia_irq_v106_poll(&irq,&cia))
        aga_intreq_set(a,INTF_PORTS);
    CHECK(aga_get_ipl(a)==2);
    CHECK(irq.emitted==3u);
    aga_destroy(a);free(chip);
    printf("Pi5 REAL AGA 1.119 CIA->PORTS IRQ: %u PASS, %u FAIL\n",passed,failed);
    return !!failed;
}
