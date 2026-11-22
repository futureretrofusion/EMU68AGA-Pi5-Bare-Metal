/* EMU68AGA Pi5 v128:
 * Real Motorola 680x0 longword stack frames are 16-bit aligned,
 * not necessarily 32-bit aligned. The old guard incorrectly stopped
 * at F81A72 if A7 mod 4 == 2. */
#include <stdint.h>
#include <stdio.h>
#include "pi5_guest_stack_v128.h"
#include "pi5_rom_frame_v85.h"
static unsigned passed, failed;
#define CHECK(e) do{if(e)passed++;else{printf("FAIL %d %s\n",__LINE__,#e);failed++;}}while(0)
int main(void){
 for(unsigned i=0;i<4;i++){
     uint32_t size=(i==0?320u:i==1?256u:i==2?192u:128u)<<20;
     uint32_t end=0x08000000u+size;
     CHECK(pi5_guest_stack_even_u32_mapped_v128(0x080032f8u,size));
     CHECK(pi5_guest_stack_even_u32_mapped_v128(0x080032fau,size));
     CHECK(pi5_guest_stack_even_u32_mapped_v128(0x080032fcu,size));
     CHECK(pi5_guest_stack_even_u32_mapped_v128(end-4u,size));
     CHECK(!pi5_guest_stack_even_u32_mapped_v128(end-2u,size));
     CHECK(!pi5_guest_stack_even_u32_mapped_v128(end,size));
     CHECK(!pi5_guest_stack_even_u32_mapped_v128(0x080032f9u,size));
     CHECK(!pi5_guest_stack_even_u32_mapped_v128(0x07fffffeu,size));
 }
 CHECK(pi5_guest_stack_even_u32_mapped_v128(0x001ffffau,0));
 CHECK(pi5_guest_stack_even_u32_mapped_v128(0x001ffffcu,0));
 CHECK(!pi5_guest_stack_even_u32_mapped_v128(0x001ffffeu,0));
 CHECK(!pi5_guest_stack_even_u32_mapped_v128(0x00200000u,320u<<20));
 CHECK(!pi5_guest_stack_even_u32_mapped_v128(0x080032fa,0));
 CHECK(!pi5_guest_stack_even_u32_mapped_v128(0x080032fa,32u<<20));
 /* No assumption on host endianness: explicitly decode 680x0 BE.
  * The same valid bytes can reside at either even (A7 mod4=2)
  * or four-byte aligned (A7 mod4=0) guest stack address. */
 const uint8_t data[]={0xaa,0xbb,0x00,0xf8,0x1a,0x6e,0xde,0xad,0xbe,0xef};
 CHECK(pi5_guest_stack_even_read_be32_v128((uintptr_t)(data+2))==0x00f81a6eu);
 CHECK(pi5_guest_stack_even_read_be32_v128((uintptr_t)(data+6))==0xdeadbeefu);
 CHECK(pi5_frame_classify_v85(1,1,
          pi5_guest_stack_even_read_be32_v128((uintptr_t)(data+2)))==
          PI5_FRAME_DIRECT_BSR_V85);
 CHECK(pi5_frame_classify_v85(1,1,0x00f81b72u)==PI5_FRAME_INDIRECT_JSR_V85);
 CHECK(pi5_frame_classify_v85(1,1,0)==PI5_FRAME_INVALID_V85);
 CHECK(pi5_frame_classify_v85(1,1,0xffffffffu)==PI5_FRAME_INVALID_V85);
 CHECK(pi5_frame_classify_v85(1,1,0x00f81b73u)==PI5_FRAME_INVALID_V85);
 printf("PASS Pi5 v128 68K even-aligned stack/return: %u passed %u failed\n",passed,failed);
 return failed?1:0;
}
