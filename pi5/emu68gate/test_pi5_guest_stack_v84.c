#include <stdio.h>
#include <stdint.h>
#include "pi5_guest_stack_v84.h"
#include "pi5_frameguard_v75.h"
static int ck(uint32_t addr,uint32_t bytes,int ok) {
    int got=pi5_guest_stack_u32_mapped_v84(addr,bytes);
    if(got!=ok) {
        printf("FAIL addr %08x bytes %u got %d expected %d\n",
               addr,bytes,got,ok);return 1;
    }
    return 0;
}
int main(void) {
 int e=0;
 for(unsigned mi=0;mi<4;mi++){
   uint32_t size=(mi==0?320u:mi==1?256u:mi==2?192u:128u)<<20;
   uint32_t end=UINT32_C(0x08000000)+size;
   e+=ck(0x080032f8,size,1); /* EXACT v83 hardware A7 */
   e+=ck(0x080032fc,size,1); /* EXACT v83 caller A7 */
   e+=ck(0x08003300,size,1); /* POP A2 observation */
   e+=ck(0x08000000,size,1);
   e+=ck(end-4,size,1);
   e+=ck(end,size,0);
   e+=ck(end+4,size,0);
 }
 e+=ck(0x080032f8,0,0);
 e+=ck(0x080032f8,0x02000000,0);
 e+=ck(0,0,1); /* explicitly mapped guest CHIP page zero */
 e+=ck(0x001ffffc,0,1);
 e+=ck(0x00200000,320u<<20,0);
 e+=ck(0x07fffffc,320u<<20,0);
 e+=ck(0x0c800000,320u<<20,1); /* real Fast RAM, not unmapped */
 e+=ck(0x080032fa,320u<<20,0);
 e+=ck(0x1c000000,320u<<20,0);
 e+=ck(0xffffffff,320u<<20,0);
 /* Correct return frame across BSR, A2-push, A2-pop, RTS in Fast RAM. */
 const uint32_t ret=UINT32_C(0x00f81a6e);
 e+=pi5_native_bad_return_frame_v75(1,0x080032f8,0x080032f8,ret);
 e+=pi5_native_bad_return_frame_v75(2,0x080032f4,0x080032f8,ret);
 e+=pi5_native_bad_return_frame_v75(3,0x080032f8,0x080032f8,ret);
 if(!pi5_native_bad_return_frame_v75(1,0x080032f8,0x080032f8,0))e++;
 if(e){printf("FAIL %d guest Fast RAM stack mapping checks\n",e);return 1;}
 puts("PASS Pi5 v84 320/256/192/128 MiB Fast RAM stack guard, exact v83 hardware A7, valid BSR/POP/RTS and reject invalid boundaries");
 return 0;
}