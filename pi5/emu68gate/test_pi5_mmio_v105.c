#include <stdint.h>
#include <stdio.h>
#include "pi5_aga_sync_mmio_v91.h"
static unsigned passed,failed;
#define CK(expr) do{if(expr)passed++;else {failed++;printf("FAIL line %d: %s\n",__LINE__,#expr);}}while(0)
static void check(uint32_t op,unsigned rn,unsigned rt,uint64_t a,uint32_t size,uint32_t value) {
 uint64_t regs[31]={0};
 pi5_custom_write_v89_t r={0};
 regs[rn]=a;regs[rt]=value;
 int ok=pi5_custom_decode_v89(op,UINT64_C(0x9600004f),a,regs,&r);
 CK(ok && r.addr==a && r.size==size && r.value==value);
}
int main(void) {
 /* Correct native A64 for STR W10,[X13], even though 680x0 custom
  * address DFF072 is not 4-byte aligned. */
 check(UINT32_C(0xb90001aa),13u,10u,0xdff072u,4u,0x12345678u);
 check(UINT32_C(0xb90001aa),13u,10u,0xdff05au,4u,0x12345678u);
 check(UINT32_C(0xb90001aa),13u,10u,0xdff070u,4u,0x12345678u);
 check(UINT32_C(0x790001aa),13u,10u,0xdff072u,2u,0x00001234u);
 check(UINT32_C(0xb80001aa),13u,10u,0xdff072u,4u,0x12345678u);
 {uint64_t x[31]={0};pi5_custom_write_v89_t r={0};x[13]=0xdff073;x[10]=0x12345678;
 CK(!pi5_custom_decode_v89(0xb90001aa,0x9600004f,0xdff073,x,&r));}
 {uint64_t x[31]={0};pi5_custom_write_v89_t r={0};x[13]=0xdff1fe;x[10]=0x12345678;
 CK(!pi5_custom_decode_v89(0xb90001aa,0x9600004f,0xdff1fe,x,&r));}
 {uint64_t x[31]={0};pi5_custom_write_v89_t r={0};x[13]=0xbfe501;x[10]=0x12345678;
 CK(!pi5_custom_decode_v89(0xb90001aa,0x9600004f,0xbfe501,x,&r));}
 printf("Pi5 v105 16-bit MMIO decoder: %u passed %u failed\n",passed,failed);
 return !!failed;
}
