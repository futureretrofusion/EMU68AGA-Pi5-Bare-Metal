/* v1.24 exact first-fault ROM-write probe, no generic bypass. */
#include <stdio.h>
#include <stdint.h>
#include "pi5_rom_write_v124.h"
static unsigned pass,fail;
#define CHECK(x) do{if(x)pass++;else{fail++;printf("FAIL L%d %s\n",__LINE__,#x);}}while(0)
int main(void){
    uint64_t r[31]={0};
    pi5_rom_write_v124_t c={0};
    const uint64_t esr=0x9600004full,far=0x00f80000ull,elr=0x102001a1d4ull;
    r[6]=far;r[4]=0xa5c3u;r[18]=0x08018020u;
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,esr,far,elr,r,&c)==1);
    CHECK(c.address==far && c.value==0xa5c3u && c.guest_pc==0x08018020u);
    CHECK(pi5_rom_write_decode_v124(0x1a8754e7u,esr,far,elr,r,&c)==0);
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,0x96000047u,far,elr,r,&c)==0);
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,esr,far+2u,elr,r,&c)==0);
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,esr,far,0x41b3c0u,r,&c)==0);
    r[6]=far+2u;
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,esr,far,elr,r,&c)==0);
    r[6]=far;
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,esr,far,elr,0,&c)==0);
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,esr,far,elr,r,0)==0);
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,esr,far,elr+1u,r,&c)==0);
    CHECK(pi5_rom_write_decode_v124(0x790000c4u,esr,far,0x1020200000ull,r,&c)==0);
    printf("v124 exact, bounded 16-bit ROM-write decoder: %u PASS, %u FAIL\n",pass,fail);
    return !!fail;
}
