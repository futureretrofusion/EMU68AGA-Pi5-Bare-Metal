#include <stdio.h>
#include <stdint.h>
#include "pi5_guest_exec_v88.h"
static int t(uint32_t pc,uint32_t fast,int expected){
    int got=pi5_guest_pc_mapped_v88(pc,fast);
    if(got!=expected){
       printf("FAIL guest PC=%08x fast=%08x got %d expected %d\n",
           pc,fast,got,expected);return 1;
    }return 0;
}
int main(void){
    int e=0;
    for(unsigned n=0;n<4;n++){
      uint32_t f=(n==0?320u:n==1?256u:n==2?192u:128u)<<20;
      e+=t(0x00f800d2,f,1); /* actual Kickstart reset vector */
      e+=t(0x00f81b72,f,1); /* actual ROM JSR continuation */
      e+=t(0x00e00002,f,1);
      e+=t(0x00000400,f,1); /* Chip RAM executable */
      e+=t(0x001ffffe,f,1);
      e+=t(0x00c00000,f,1);
      e+=t(0x00c7fffe,f,1);
      e+=t(0x08014000,f,1); /* actual 68K code loaded into Fast */
      e+=t(0x08000000+f-2u,f,1);
      e+=t(0x08000000+f,f,0);
      e+=t(0x08000000+f+2u,f,0);
      e+=t(0x00200000,f,0);
      e+=t(0x00c80000,f,0);
      e+=t(0x00da8000,f,0); /* Gayle register */
      e+=t(0x00dff000,f,0); /* custom MMIO */
      e+=t(0x00f00000,f,0);
      e+=t(0x00e80000,f,0);
      e+=t(0x08014001,f,0); /* unaligned instruction fetch */
    }
    e+=t(0x08014000,0,0);
    e+=t(0x08014000,32u<<20,0); /* unapproved RAM size */
    e+=t(0,320u<<20,0);
    if(e)return 1;
    puts("PASS v88 Kickstart reset ROM + 2MiB Chip + 512KiB Slow + all four firmware backed Fast RAM execution ranges; rejects holes/MMIO/out of bounds");
    return 0;
}
