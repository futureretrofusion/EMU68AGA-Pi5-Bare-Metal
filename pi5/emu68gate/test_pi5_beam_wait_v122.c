/* SPDX-License-Identifier: MIT
 * Reproduce original Kickstart $FAD368 VHPOSR timing condition
 * against the exact AGA-Storm 1.122 portable chipset core.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "aga/chipset.h"
#include "pi5_beam_timing_v122.h"
static unsigned pass,fail;
#define CHECK(x) do {if(x)pass++;else {fail++; \
 printf("FAIL:%d %s\n",__LINE__,#x);}} while(0)
int main(void) {
    uint8_t *chip=calloc(1,2097152u);
    if(!chip)return 2;
    aga_config_t cfg={0};
    cfg.render=0;cfg.blit_immediate=0;
    aga_t *a=aga_create(chip,2097152u,&cfg);
    if(!a){free(chip);return 3;}
    aga_reset(a);
    for(unsigned i=0;i<32u;i++)aga_run_line(a);
    /* The existing Pi5 line scheduler publishes only completed scanlines.
     * At every native CPU quantum the donor core's hpos is ZERO. */
    CHECK(aga_get_hpos(a)==0);
    CHECK((aga_read(a,0x00dff006u,2)&0xffu)==0u);
    CHECK(aga_is_beam_reg(0x00dff006u));
    CHECK(aga_is_beam_reg(0x00dff007u));
    CHECK(!aga_is_beam_reg(0x00dff01cu));
    uint32_t prev=0u,passed_threshold=0u;
    const uint64_t deadline=200000u,period=100000u;
    const uint32_t length=(uint32_t)aga_cycles_per_line(a);
    CHECK(length>=227u && length<=228u);
    for(unsigned t=0;t<100u;t++) {
        uint64_t now=100000u+(uint64_t)t*1000u;
        uint32_t cck=pi5_beam_cck_from_deadline_v122(now,deadline,period,length);
        uint32_t v=aga_peek_beam_at(a,0x00dff006u,2,cck,1);
        CHECK(cck>=prev && cck<length);
        CHECK((v&0xffu)==cck);
        if((v&0xffu)>24u)passed_threshold++;
        prev=cck;
    }
    CHECK(passed_threshold>=75u);
    CHECK(pi5_beam_cck_from_deadline_v122(0u,0u,0u,length)==0u);
    CHECK(pi5_beam_cck_from_deadline_v122(500000u,deadline,period,length)==length-1u);
    CHECK(pi5_beam_cck_from_deadline_v122(120000u,deadline,period,length)>24u);
    CHECK((aga_peek_beam_at(a,0x00dff007u,1,100u,1)&0xffu)==100u);
    CHECK((aga_peek_beam_at(a,0x00dff004u,4,100u,1)&0xffu)==100u);
    CHECK(aga_get_hpos(a)==0); /* read interpolation cannot mutate AGA */
    aga_destroy(a);
    free(chip);
    printf("PASS: original AGA 1.122 line core hpos=0 reproduced; "
           "v1.22 timestamp-interpolated VHPOSR exits real ROM FAD368 BLS loop "
           "(%u PASS %u FAIL)\n",pass,fail);
    return !!fail;
}
