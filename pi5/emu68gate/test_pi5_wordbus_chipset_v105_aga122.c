/* Real donor AGA bus semantics test: GPL-2.0-only */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include "aga/chipset.h"
#include "../chipset122/core/src/internal.h"
static unsigned pass,fail;
#define CHECK(x) do{if(x)pass++;else{fail++;printf("FAIL line %d %s\n",__LINE__,#x);}}while(0)
int main(void) {
 uint8_t *chip=(uint8_t*)calloc(1,2097152u);
 if(!chip)return 2;
 aga_config_t cfg={0};cfg.render=0;cfg.blit_immediate=0;
 aga_t *a=aga_create(chip,2097152u,&cfg);
 if(!a){free(chip);return 3;}
 CHECK(a->blt.bdat==0u && a->blt.adat==0u);
 aga_write(a,0x00dff072u,0x12345678u,4); /* original AGA donor 32bit */
 CHECK(a->blt.bdat==0x1234u);
 CHECK(a->blt.adat==0x5678u);
 aga_reset(a);
 /* V105 genuine 680x0 wordbus order at unaligned-to-long address */
 aga_write(a,0x00dff072u,0x1234u,2);
 aga_write(a,0x00dff074u,0x5678u,2);
 CHECK(a->blt.bdat==0x1234u);
 CHECK(a->blt.adat==0x5678u);
 aga_reset(a);
 aga_write(a,0x00dff072u,0xabcd,2);
 aga_write(a,0x00dff074u,0xff00,2);
 CHECK(a->blt.bdat==0xabcdu && a->blt.adat==0xff00u);
 aga_destroy(a);free(chip);
 printf("V105 unmodified AGA 1.119 BLTBDAT/BLTADAT longword split: %u PASS / %u FAIL\n",pass,fail);
 return !!fail;
}
