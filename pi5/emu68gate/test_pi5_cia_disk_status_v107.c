#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pi5_cia_disk_status_v107.h"
static unsigned passed,failed;
#define CK(c) do{if(c)passed++;else{failed++;printf("FAIL %d: %s\n",__LINE__,#c);}}while(0)
int main(void) {
    uint8_t *chip=calloc(1,2097152u);
    uint8_t *adf=calloc(1,901120u);
    if(!chip || !adf)return 2;
    pi5_aga119_t aga={0};
    CK(pi5_aga119_init(&aga,chip,2097152u,0,0)==0);
    CK(pi5_aga119_insert_adf(&aga,0,adf,901120u,1)==0);
    pi5_cia_v61_t cia;pi5_cia_v61_reset(&cia);
    pi5_cia_disk_status_v107_t s={0};
    uint8_t shadow[0x400]={0};
    pi5_cia_disk_refresh_v107(&s,&aga,&cia,shadow);
    CK((shadow[1]&0x3cu)==0x3cu); /* no selected drive */
    pi5_aga119_ciab_prb(&aga,0x77u); /* DF0 selected, motor on */
    pi5_cia_disk_refresh_v107(&s,&aga,&cia,shadow);
    CK(s.last_selected==1u);
    CK((shadow[1]&0x20u)==0u); /* READY active */
    CK((shadow[1]&0x10u)==0u); /* track 0 */
    CK((shadow[1]&0x08u)==0u); /* write protected */
    CK((shadow[1]&0x04u)==0u); /* change latched */
    CK(s.select_edges==1u);
    pi5_aga119_ciab_prb(&aga,0x7fu); /* deselect, motor stays latched */
    pi5_cia_disk_refresh_v107(&s,&aga,&cia,shadow);
    CK(s.last_selected==0u);
    CK((shadow[1]&0x3cu)==0x3cu);
    CK(s.select_edges==2u);
    /* Drive input bits are not allowed to corrupt output overlay PA0. */
    CK(pi5_cia_v61_write(&cia,0,0,0xfeu)!=0);
    CK(pi5_cia_v61_write(&cia,0,2,0x01u)!=0);
    pi5_aga119_ciab_prb(&aga,0x77u);
    pi5_cia_disk_refresh_v107(&s,&aga,&cia,shadow);
    CK((shadow[1]&0x01u)==0u);
    CK(cia.rom_overlay==0u);
    CK((shadow[1]&0x3cu)==0u);
    CK(shadow[0x201]==1u);
    CK(s.refreshes==4u && s.select_edges==3u);
    printf("Pi5 immediate CIA disk status + original AGA core: %u PASSED %u FAILED\n",passed,failed);
    return !!failed;
}
