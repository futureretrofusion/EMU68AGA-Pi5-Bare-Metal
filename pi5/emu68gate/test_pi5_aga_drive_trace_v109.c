#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "pi5_aga_drive_trace_v109.h"
#include "pi5_ciab_control_v108.h"
#include "pi5_cia_disk_status_v107.h"
static unsigned pass,fail;
#define CHK(x) do{if(x)pass++;else {fail++;printf("FAIL %d: %s\n",__LINE__,#x);}}while(0)
int main(void) {
 uint8_t *chip=calloc(1,2097152u),*adf=calloc(1,901120u);
 if(!chip || !adf)return 2;
 pi5_aga119_t aga={0};
 CHK(pi5_aga119_init(&aga,chip,2097152u,0,0)==0);
 CHK(pi5_aga119_insert_adf(&aga,0,adf,901120u,1)==0);
 pi5_cia_v61_t cia;pi5_cia_v61_reset(&cia);
 pi5_ciab_control_v108_t cb={0};cb.effective=255u;
 pi5_cia_disk_status_v107_t sen={0};
 uint8_t shadow[0x400]={0};
 /* Enable all drive output pins, then play the EXACT hardware v108
  * observed PRB sequence F5->F4->F5->FF. Initial CHNG is asserted. */
 CHK(pi5_ciab_control_v108_write(&cb,&cia,&aga,3u,255u));
 CHK(pi5_ciab_control_v108_write(&cb,&cia,&aga,1u,0xf5u));
 uint8_t pra=pi5_cia_disk_refresh_v107(&sen,&aga,&cia,shadow);
 uint32_t st=pi5_aga_drive_trace_v109(aga.core,pra);
 CHK(((st>>16)&0x35u)==0x35u); /* inserted, CHNG, TK0, selected */
 CHK(((st>>8)&255u)==0u); /* cylinder0 */
 CHK((st&255u)==0xf5u);
 CHK((pra&0x3cu)==0u); /* selected ready, TK0, WPRO, CHNG low */
 CHK(pi5_ciab_control_v108_write(&cb,&cia,&aga,1u,0xf4u));
 pra=pi5_cia_disk_refresh_v107(&sen,&aga,&cia,shadow);
 st=pi5_aga_drive_trace_v109(aga.core,pra);
 CHK(((st>>16)&4u)==0u); /* CHANGE clears on step */
 CHK(((st>>8)&255u)==1u); /* inward step from cylinder0 */
 CHK((pra&0x04u)==4u); /* CHNG now inactive */
 CHK((pra&0x10u)==0x10u); /* TK0 no longer asserted */
 CHK(pi5_ciab_control_v108_write(&cb,&cia,&aga,1u,0xf5u));
 CHK(pi5_ciab_control_v108_write(&cb,&cia,&aga,1u,0xffu));
 pra=pi5_cia_disk_refresh_v107(&sen,&aga,&cia,shadow);
 st=pi5_aga_drive_trace_v109(aga.core,pra);
 CHK(((st>>16)&0x20u)==0u); /* deselected */
 CHK(((st>>16)&1u)==1u); /* disk still inserted */
 CHK(((st>>16)&2u)==0u); /* motor still OFF */
 CHK((pra&0x3cu)==0x3cu); /* inactive sensors when deselected */
 CHK((st&255u)==0xffu);
 printf("v109 real donor drive-state trace: %u PASS %u FAIL\n",pass,fail);
 return !!fail;
}
