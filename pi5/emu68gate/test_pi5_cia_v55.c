#include "pi5_cia_v55.h"
#include <stdio.h>
#include <stdlib.h>
#define CK(x) do{if(!(x)){fprintf(stderr,"FAIL line %d: %s\\n",__LINE__,#x);exit(1);}}while(0)
int main(void){
    pi5_cia_v55_t c;
    pi5_cia_v55_reset(&c);
    int ch=-1;unsigned reg=99;uint8_t v=0;
    CK(pi5_cia_v55_decode(0xbfa001,1,&ch,&reg) && ch==0 && reg==0);
    CK(pi5_cia_v55_decode(0xbfa201,1,&ch,&reg) && ch==0 && reg==2);
    CK(pi5_cia_v55_decode(0xbfe001,1,&ch,&reg) && ch==0 && reg==0);
    CK(pi5_cia_v55_decode(0xbfe201,1,&ch,&reg) && ch==0 && reg==2);
    CK(pi5_cia_v55_decode(0xbfd100,1,&ch,&reg) && ch==1 && reg==1);
    CK(pi5_cia_v55_decode(0xbf0001,1,&ch,&reg) && ch==0 && reg==0);
    CK(pi5_cia_v55_decode(0xbf0000,1,&ch,&reg) && ch==1 && reg==0);
    CK(!pi5_cia_v55_decode(0xbfa000,1,&ch,&reg));
    CK(!pi5_cia_v55_decode(0xbfe000,1,&ch,&reg));
    CK(!pi5_cia_v55_decode(0xbfa001,2,&ch,&reg));
    CK(!pi5_cia_v55_decode(0xdff180,1,&ch,&reg));
    CK(c.rom_overlay==1 && c.ddra[0]==0);
    CK(pi5_cia_v55_write(&c,0,0,0)==1);
    CK(c.rom_overlay==1); /* PRA cleared while DDRA remains input */
    CK(pi5_cia_v55_write(&c,0,2,0)==1);
    CK(c.rom_overlay==1);
    CK(pi5_cia_v55_write(&c,0,2,3)==1);
    CK(c.rom_overlay==0); /* ROM removed after DDRA output */
    pi5_cia_v55_inputs(&c,0xc3,0xff);
    CK(pi5_cia_v55_read(&c,0,0,&v)==1 && v==0xc0);
    CK(pi5_cia_v55_read(&c,0,2,&v)==1 && v==3);
    CK(pi5_cia_v55_write(&c,0,0,1)==1 && c.rom_overlay==1);
    CK(pi5_cia_v55_write(&c,0,0,0)==1 && c.rom_overlay==0);
    CK(!pi5_cia_v55_read(&c,0,4,&v)); /* timer not a RAM shadow */
    CK(!pi5_cia_v55_write(&c,0,13,0)); /* ICR unsupported */
    puts("PASS: CIA-A mirrors, byte lanes, port DDR, OVL sequence; unknown CIA registers rejected");
    return 0;
}
