/* Pi5 v1.26 real A64 opcodes assembled with aarch64-linux-gnu-as.
 * Decode only stores to the mapped Amiga Kickstart ROM bus. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pi5_rom_bus_v126.h"
static unsigned pass,fail;
#define CK(x) do{if(x)pass++;else{fail++;printf("FAIL:%d %s\n",__LINE__,#x);}}while(0)
int main(void) {
    uint64_t regs[31]={0};
    pi5_rom_bus_store_v126_t a={0};
    const uint64_t rx=UINT64_C(0x102001a1d4);
    const uint64_t esr=UINT64_C(0x9600004f);
    regs[6]=UINT64_C(0x00f80000);
    regs[4]=UINT64_C(0x1234cdef);
    CK(pi5_rom_bus_decode_v126(0x390000c4,esr,0xf80000,rx,regs,&a) &&
       a.size==1 && a.value==0xef && a.rt==4);
    CK(pi5_rom_bus_decode_v126(0x790000c4,esr,0xf80000,rx,regs,&a) &&
       a.size==2 && a.value==0xcdef && !a.writeback);
    CK(pi5_rom_bus_decode_v126(0xb90000c4,esr,0xf80000,rx,regs,&a) &&
       a.size==4 && a.value==0x1234cdef);
    CK(pi5_rom_bus_decode_v126(0x790004c4,esr,0xf80002,rx,regs,&a) &&
       a.far==0xf80002 && a.size==2);
    regs[6]=0xf80002;
    CK(pi5_rom_bus_decode_v126(0x781fe0c4,esr,0xf80000,rx,regs,&a) &&
       !a.writeback && a.far==0xf80000);
    regs[6]=0xf80000;
    CK(pi5_rom_bus_decode_v126(0x780024c4,esr,0xf80000,rx,regs,&a) &&
       a.writeback && a.new_base==0xf80002);
    CK(pi5_rom_bus_decode_v126(0x78002cc4,esr,0xf80002,rx,regs,&a) &&
       a.writeback && a.new_base==0xf80002);
    regs[7]=1;
    CK(pi5_rom_bus_decode_v126(0x782778c4,esr,0xf80002,rx,regs,&a) &&
       !a.writeback && a.value==0xcdef);
    CK(pi5_rom_bus_decode_v126(0x782758c4,esr,0xf80002,rx,regs,&a));
    CK(pi5_rom_bus_decode_v126(0x7827d8c4,esr,0xf80002,rx,regs,&a));
    regs[6]=0xe00000;
    CK(pi5_rom_bus_decode_v126(0x790000c4,esr,0xe00000,rx,regs,&a));
    regs[6]=0xf80000;
    CK(!pi5_rom_bus_decode_v126(0x794000c4,esr,0xf80000,rx,regs,&a)); /* LDRH */
    CK(!pi5_rom_bus_decode_v126(0xf90000c4,esr,0xf80000,rx,regs,&a)); /* STR X */
    CK(!pi5_rom_bus_decode_v126(0x790003e4,esr,0xf80000,rx,regs,&a)); /* SP */
    CK(!pi5_rom_bus_decode_v126(0x1a8754e7,esr,0xf80000,rx,regs,&a)); /* CINC */
    CK(!pi5_rom_bus_decode_v126(0x790000c4,0x9600000f,0xf80000,rx,regs,&a)); /* load fault */
    CK(!pi5_rom_bus_decode_v126(0x790000c4,0x8600004f,0xf80000,rx,regs,&a)); /* instruction abort */
    CK(!pi5_rom_bus_decode_v126(0x790000c4,0x96000047,0xf80000,rx,regs,&a)); /* translation fault */
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr,0xf00000,rx,regs,&a)); /* unmapped ROM */
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr,0xf80000,0xf80000,regs,&a)); /* not JIT */
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr,0xf80000,rx+1,regs,&a)); /* unaligned ELR */
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr,0xf80000,0x1020200000ULL,regs,&a));
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr,0xf80000,rx,0,&a));
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr,0xf80000,rx,regs,0));
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr,0xf80001,rx,regs,&a)); /* odd 68k word */
    CK(!pi5_rom_bus_decode_v126(0x790004c4,esr,0xf80000,rx,regs,&a)); /* actual FAR disagreement */
    CK(!pi5_rom_bus_decode_v126(0xb90000c4,esr,0xf80002,rx,regs,&a));
    regs[6]=0xfffffe;
    CK(!pi5_rom_bus_decode_v126(0xb90000c4,esr,0xfffffe,rx,regs,&a)); /* F8 ROM end */
    regs[6]=0xf80ffe;
    CK(!pi5_rom_bus_decode_v126(0xb90000c4,esr,0xf80ffe,rx,regs,&a)); /* page crossing */
    regs[6]=UINT64_C(0x100000000)+0xf80000;
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr,0xf80000,rx,regs,&a)); /* no truncation to 32bit */
    regs[6]=0xf80000;
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr|0x400u,0xf80000,rx,regs,&a)); /* invalid FAR flag */
    CK(!pi5_rom_bus_decode_v126(0x790000c4,esr|0x80u,0xf80000,rx,regs,&a)); /* page table walk */
    printf("Pi5 v1.26 ROM bus A64 decoder: %u PASS / %u FAIL\n",pass,fail);
    return fail?1:0;
}
