#include <stdint.h>
#include <stdio.h>
#include "pi5_aga_sync_mmio_v89.h"
#define W UINT64_C(0x9600004f)
#define R UINT64_C(0x9600000f)
static uint64_t regs[31];
static int check(uint32_t ins,uint64_t esr,uint64_t far,
                 uint32_t base,uint32_t expected_value,unsigned expected_size,int ok){
    pi5_custom_write_v89_t w={0};
    regs[13]=base;regs[4]=UINT64_C(0x0000123480008008);
    int got=pi5_custom_decode_v89(ins,esr,far,regs,&w);
    if(got!=ok || (ok&&(w.size!=expected_size ||
                         w.addr!=(uint32_t)far || w.value!=expected_value))){
        printf("FAIL A64=%08x ESR=%08llx FAR=%08llx GOT=%d WANT=%d\n",
              ins,(unsigned long long)esr,(unsigned long long)far,got,ok);
        return 1;
    }
    return 0;
}
int main(void){
  int e=0;
  e+=check(0x790049a4,W,0xdff024,0xdff000,0x8008,2,1);
  e+=check(0x780241a4,W,0xdff024,0xdff000,0x8008,2,1);
  e+=check(0x390091a4,W,0xdff024,0xdff000,0x08,1,1);
  e+=check(0x380241a4,W,0xdff024,0xdff000,0x08,1,1);
  e+=check(0xb90025a4,W,0xdff024,0xdff000,0x80008008,4,1);
  e+=check(0xb80241a4,W,0xdff024,0xdff000,0x80008008,4,1);
  e+=check(0x790049bf,W,0xdff024,0xdff000,0,2,1);
  /* TWO physically separate identical native stores to DSKLEN:
   * both MUST decode to distinct events; no shadow-difference gate. */
  pi5_custom_write_v89_t a={0},b={0};
  regs[13]=0xdff000;regs[4]=0x8008;
  int first=pi5_custom_decode_v89(0x790049a4,W,0xdff024,regs,&a);
  int second=pi5_custom_decode_v89(0x790049a4,W,0xdff024,regs,&b);
  if(first!=1 || second!=1 || a.value!=0x8008 || b.value!=0x8008)e++;
  e+=check(0x790049a4,R,0xdff024,0xdff000,0,0,0);  /* no read */
  e+=check(0x790049a4,0x96000047,0xdff024,0xdff000,0,0,0); /* L3 translation, not RO permission */
  e+=check(0x790049a4,0x9600004e,0xdff024,0xdff000,0,0,0);
  e+=check(0x790049a4,W,0xdff024,0xdff004,0,0,0); /* wrong base */
  e+=check(0x790049a4,W,0xdff025,0xdff001,0,0,0); /* unaligned */
  e+=check(0x790049a4,W,0xbfe024,0xbfe000,0,0,0); /* CIA must not route */
  e+=check(0x790049a4,W,0xc00024,0xc00000,0,0,0); /* Slow RAM */
  e+=check(0x790049a4,W,0xdff224,0xdff200,0,0,0); /* outside base registers */
  e+=check(0x790049a4,W,0xe00024,0xe00000,0,0,0); /* ROM */
  e+=check(0x780245a4,W,0xdff024,0xdff000,0,0,0); /* postindex forbidden */
  e+=check(0x794049a4,W,0xdff024,0xdff000,0,0,0); /* no loads */
  e+=check(0xd503201f,W,0xdff024,0xdff000,0,0,0); /* no NOP */
  if(e)return 1;
  puts("PASS Pi5 v89 signed A64 custom-permission 8/16/32-bit stores, two identical DSKLEN writes, exact FAR/ESR and negative MMIO guards");
  return 0;
}
