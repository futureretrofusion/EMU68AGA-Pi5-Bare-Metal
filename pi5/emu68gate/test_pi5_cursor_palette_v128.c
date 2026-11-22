/* Pi5 v1.28 hardware pointer palette regression.
 * The original AGA-Storm 1.122 core must preserve sprite0 COLOR17-19
 * as the ROM writes them. Red is 0xFF2222, not BGR or fixed light gray.
 * Diagnostic build reports live hardware palette rather than forcing red.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "aga/chipset.h"
#include "aga/regs.h"
static unsigned good,bad;
#define CHECK(x) do{if(x)good++;else{printf("FAIL line%d %s\n",__LINE__,#x);bad++;}}while(0)
int main(void){
 uint32_t n=2u*1024u*1024u;
 uint8_t *chip=calloc(n,1);
 CHECK(chip!=NULL);
 if(!chip)return 1;
 aga_config_t cfg={0};
 aga_t *a=aga_create(chip,n,&cfg);
 CHECK(a!=NULL);
 if(!a){free(chip);return 1;}
 /* Native 68K writes 12-bit COLOR17 through original custom bus. */
 aga_write(a,0x00dff1a2u,0xf22u,2);
 aga_write(a,0x00dff1a4u,0x000u,2);
 aga_write(a,0x00dff1a6u,0xfdau,2);
 CHECK(aga_peek_color(a,17)==0xff2222u);
 CHECK(aga_peek_color(a,18)==0x000000u);
 CHECK(aga_peek_color(a,19)==0xffddaau);
 aga_write(a,0x00dff10cu,0x0011u,2);
 CHECK((aga_peek_reg(a,BPLCON4)&0xffu)==0x11u);
 /* Change only original COLOR17, no baked-in red pointer. */
 aga_write(a,0x00dff1a2u,0x05fu,2);
 CHECK(aga_peek_color(a,17)==0x0055ffu);
 CHECK(aga_peek_color(a,19)==0xffddaau);
 /* Recover red via the next original software palette write. */
 aga_write(a,0x00dff1a2u,0xf22u,2);
 CHECK(aga_peek_color(a,17)==0xff2222u);
 /* AGA BPLCON3 low nibble updates must preserve high red nibble. */
 aga_write(a,0x00dff106u,0x0e00u,2);
 aga_write(a,0x00dff1a2u,0x005u,2);
 CHECK(aga_peek_color(a,17)==0xf02025u);
 CHECK(aga_peek_color(a,18)==0);
 printf("PASS Pi5 v128 original AGA COLOR17-19 pointer palette %u checks %u failures\n",good,bad);
 aga_destroy(a);
 free(chip);
 return bad?1:0;
}
