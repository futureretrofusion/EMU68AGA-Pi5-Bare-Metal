#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "../chipset122/core/src/internal.h"
#include "../chipset119/bridge.h"
#define CHK(x) do{if(x)pass++;else {fail++;printf("FAIL %d: %s\n",__LINE__,#x);}}while(0)
int main(void) {
 unsigned pass=0,fail=0;
 uint8_t *chip=calloc(1,2097152u),*adf=calloc(1,901120u);
 if(!chip||!adf)return 2;
 pi5_aga119_t b={0};
 CHK(pi5_aga119_init(&b,chip,2097152u,0,0)==0);
 CHK(pi5_aga119_insert_adf(&b,0,adf,901120u,1)==0);
 b.core->dsk->dskbytr=0x80abu;
 uint32_t first=pi5_aga119_custom_read(&b,0xdff01au,2);
 CHK(first==0x80abu);
 CHK(b.core->dsk->dskbytr==0x00abu);
 uint32_t second=pi5_aga119_custom_read(&b,0xdff01au,2);
 CHK(second==0x00abu); /* destructive read only once */
 b.core->clxdat=0x1234u;
 CHK(pi5_aga119_custom_read(&b,0xdff00eu,2)==0x9234u);
 CHK(b.core->clxdat==0u);
 printf("Pi5 v118 original AGA119 DSKBYTR and CLXDAT read acknowledgements: %u PASS %u FAIL\n",pass,fail);
 return fail!=0;
}
