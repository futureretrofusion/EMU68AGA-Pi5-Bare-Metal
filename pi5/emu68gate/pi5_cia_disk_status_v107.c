#include "pi5_cia_disk_status_v107.h"
/* CIA-B PRB drives floppy select/motor/step. CIA-A PRA contains the
 * resultant READY/TK0/WPROT/CHNG on the same virtual bus cycle.
 * Previous code deferred CIA-A shadow update until the next native
 * 4096-instruction scheduling boundary, too late for Kickstart's
 * select -> immediate PRA read. */
uint8_t pi5_cia_disk_refresh_v107(pi5_cia_disk_status_v107_t *s,
   pi5_aga119_t *aga, pi5_cia_v61_t *cia, uint8_t *shadow) {
    if(!s || !aga || !cia || !shadow)return 0xffu;
    uint64_t raw=UINT64_C(0xff);
    (void)pi5_aga119_trap_read(aga,UINT64_C(0x00bfe001),1,&raw);
    const uint8_t sensor=(uint8_t)raw;
    /* CIA-A PA0 is an output only after DDRA, and must not lose
     * its overlay bit when disk input pins change. */
    pi5_cia_v61_inputs(cia,sensor,0xffu);
    uint8_t read_pra=0xffu;
    (void)pi5_cia_v61_read(cia,0,0,&read_pra);
    shadow[1]=read_pra;
    shadow[0x201]=cia->ddra[0];
    const uint8_t prb=aga->ciab_prb;
    const uint8_t sel=(uint8_t)((prb&0x08u)==0u);
    if(s->refreshes && sel!=s->last_selected)
        s->select_edges++;
    s->last_selected=sel;
    s->last_prb=prb;
    s->last_raw=sensor;
    s->last_pin=read_pra;
    s->refreshes++;
    return read_pra;
}
