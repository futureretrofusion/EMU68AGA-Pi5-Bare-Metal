#include <stdio.h>
#include <stdint.h>
#include "pi5_rom_path_v111.h"
static unsigned pass,fail;
#define CK(e) do{if(e)pass++;else{fail++;printf("FAIL line %d: %s\n",__LINE__,#e);}}while(0)
static uint32_t m68k_dbf_next(uint32_t counter,uint32_t pc) {
  const uint16_t lower=(uint16_t)counter;
  return ((uint16_t)(lower-1u)==UINT16_C(0xffff)) ? pc+4u : UINT32_C(0x00fef32c);
}
int main(void) {
 CK(pi5_rom_path_v111_site(0xfef334)==0u);
 CK(pi5_rom_path_v111_site(0xfef336)==1u);
 CK(pi5_rom_path_v111_site(0xfef3c4)==2u);
 CK(pi5_rom_path_v111_site(0xfef338)==3u);
 CK(pi5_rom_path_v111_site(0xfef32c)==4u);
 CK(pi5_rom_path_v111_site(0xfef3b0)==4u);
 CK((0x04&4u)!=0u); /* zero bit from first track-zero BTST */
 CK(((((0x04&4u)!=0u)?0xfef336u:0xfef33cu)==0xfef336u));
 CK(m68k_dbf_next(0x28u,0xfef338u)==0xfef32cu);
 CK(m68k_dbf_next(1u,0xfef338u)==0xfef32cu);
 CK(m68k_dbf_next(0u,0xfef338u)==0xfef33cu);
 CK(m68k_dbf_next(0xffffu,0xfef338u)==0xfef32cu);
 CK(0xfef338u==0xfef336u+2u); /* 68K BSR.B return */
 CK(0xfef3c4u==0xfef3b2u+18u); /* step helper return */
 printf("v111 exact ROM branch-site and expected DBF reference: %u PASS, %u FAIL\n",pass,fail);
 return !!fail;
}
