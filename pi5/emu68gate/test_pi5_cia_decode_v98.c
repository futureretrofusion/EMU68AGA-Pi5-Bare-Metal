#include <stdio.h>
#include <stdint.h>
#include "pi5_aga_sync_mmio_v91.h"
int main(void) {
 uint64_t regs[31]={0};pi5_custom_write_v89_t v={0};
 const uint64_t esr=UINT64_C(0x9600004f);
 unsigned pass=0,fail=0;
 const uint32_t ins=UINT32_C(0x390001a7); /* STRB W7,[X13] */
 const uint64_t addrs[]={0xbfe501,0xbfee01,0xbfe801,0xbfd100,0xbfa201,0xdff180};
 for(unsigned i=0;i<6u;i++){
   regs[13]=addrs[i];regs[7]=255;
   int ok=pi5_custom_decode_v89(ins,esr,addrs[i],regs,&v);
   if(ok && v.addr==addrs[i] && v.size==1u && v.value==255u)pass++;
   else {fail++;printf("FAIL decode %u\\n",i);}
 }
 regs[13]=0xbfc000;
 if(!pi5_custom_decode_v89(ins,esr,0xbfc000,regs,&v))pass++;else fail++;
 if(!pi5_custom_decode_v89(ins,esr&~UINT64_C(0x40),0xbfe501,regs,&v))pass++;else fail++;
 printf("CIA store decode: %u pass %u fail\\n",pass,fail);
 return !!fail;
}
