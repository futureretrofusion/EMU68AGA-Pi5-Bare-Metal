#include <stdint.h>
#include <stdio.h>
#include "pi5_rom_frame_v85.h"
#include "pi5_frameguard_v75.h"
static int ck(unsigned stage,int mapped,uint32_t ret,unsigned expected){
    unsigned actual=pi5_frame_classify_v85(stage,mapped,ret);
    if(actual!=expected){
        printf("FAIL stage %u mapped %d return %08x: got %u expected %u\n",stage,mapped,ret,actual,expected);
        return 1;
    }
    return 0;
}
int main(void){
    int n=0,e=0;
    for(unsigned stage=1;stage<=3;stage++){
        /* V84 hardware: current legitimate caller is the indirect JSR at
           F81B6E, not historical BSR at F81A6C. */
        e+=ck(stage,1,0x00f81b72,PI5_FRAME_INDIRECT_JSR_V85);n++;
        e+=ck(stage,1,0x00f81a6e,PI5_FRAME_DIRECT_BSR_V85);n++;
        e+=ck(stage,1,0x00f82600,PI5_FRAME_OTHER_CALL_V85);n++;
        e+=ck(stage,1,0x00000000,PI5_FRAME_INVALID_V85);n++;
        e+=ck(stage,1,0xffffffff,PI5_FRAME_INVALID_V85);n++;
        e+=ck(stage,1,0x00f81b73,PI5_FRAME_INVALID_V85);n++;
        e+=ck(stage,0,0x00f81b72,PI5_FRAME_INVALID_V85);n++;
    }
    /* Negative control: verify that the old v75 guard would wrongly
     * abort the exact v84 photo, while v85 accepts the JSR frame. */
    if(!pi5_native_bad_return_frame_v75(1u,
          UINT32_C(0x080032e8),UINT32_C(0x080032f8),
          UINT32_C(0x00f81b72))) e++;
    if(e)return 1;
    printf("PASS v85 %d ROM direct/indirect/unknown/invalid frame diagnostics\n",n);
    return 0;
}
