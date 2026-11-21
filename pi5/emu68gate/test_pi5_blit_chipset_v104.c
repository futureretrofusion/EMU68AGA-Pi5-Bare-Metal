/* GPL-2.0-only. Real AGA-PISTORM 1.119 blitter + Pi5 wall clock test. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "aga/chipset.h"
#include "aga/regs.h"
#include "pi5_blit_clock_v104.h"
static unsigned ok,fail;
#define CHECK(x) do{if(x)ok++;else{fail++;printf("FAIL line %d: %s\n",__LINE__,#x);}}while(0)
int main(void){
    const uint64_t freq=UINT64_C(54000000);
    uint8_t *chip=(uint8_t*)calloc(1,2097152u);
    if(!chip)return 2;
    aga_config_t cfg={0};cfg.blit_immediate=0;cfg.render=0;
    aga_t *a=aga_create(chip,2097152u,&cfg);
    if(!a){free(chip);return 3;}
    pi5_blit_clock_v104_t t={0};
    CHECK(!aga_blit_pending(a));
    CHECK((aga_read(a,0x00dff002u,2)&DMAF_BBUSY)==0u);
    aga_write(a,0x00dff058u,0x0041u,2); /* one word, one line */
    CHECK(aga_blit_pending(a)==1);
    CHECK((aga_read(a,0x00dff002u,2)&DMAF_BBUSY)!=0u);
    const uint64_t when=100000u;
    pi5_blit_note_start_v104(&t,when);
    aga_run_line(a); /* core *alone* is not host completion */
    CHECK((aga_read(a,0x00dff002u,2)&DMAF_BBUSY)!=0u);
    uint64_t hold=pi5_blit_min_delay_v104(freq,(uint32_t)aga_cycles_per_line(a));
    CHECK(!pi5_blit_ready_v104(&t,aga_blit_pending(a),when+hold-1,freq,(uint32_t)aga_cycles_per_line(a)));
    CHECK((aga_read(a,0x00dff002u,2)&DMAF_BBUSY)!=0u);
    if(pi5_blit_ready_v104(&t,aga_blit_pending(a),when+hold,freq,(uint32_t)aga_cycles_per_line(a)))
        aga_blit_complete(a);
    CHECK(aga_blit_pending(a)==0);
    CHECK((aga_read(a,0x00dff002u,2)&DMAF_BBUSY)==0);
    CHECK(aga_peek_blit_irq(a,0)==1u);
    CHECK((aga_read(a,0x00dff01eu,2)&0x0040u)!=0u); /* INTF_BLIT */
    CHECK(t.completed==1u);
    aga_destroy(a);
    free(chip);
    printf("REAL AGA 1.119 BLITTER MMIO test: %u PASS %u FAIL\n",ok,fail);
    return !!fail;
}
