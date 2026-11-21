#include <stdio.h>
#include <stdint.h>
#include "pi5_frameguard_v75.h"
static int check(unsigned stage, uint32_t sp, uint32_t expected, uint32_t value, int bad) {
  int got=pi5_native_bad_return_frame_v75(stage,sp,expected,value);
  if(got!=bad) {
    printf("FAIL stage %u sp %08x expected %08x value %08x got %d vs %d\n",stage,sp,expected,value,got,bad);
    return 1;
  }
  return 0;
}
int main(void) {
  int e=0;
  /* Actual hardware pattern would start from BSR SP=$408 -> return SP=$404 */
  e+=check(1,0x404,0x404,0xf81a6e,0);
  e+=check(2,0x400,0x404,0xf81a6e,0);
  e+=check(3,0x404,0x404,0xf81a6e,0);
  e+=check(1,0x404,0x404,0,1);
  e+=check(2,0x400,0x404,0,1);
  e+=check(3,0x404,0x404,0,1);
  e+=check(1,0x400,0x404,0xf81a6e,1);
  e+=check(2,0x3fc,0x404,0xf81a6e,1);
  e+=check(3,0x408,0x404,0xf81a6e,1);
  e+=check(0,0,0,0,0);
  e+=check(4,0,0,0,0);
  if(e)return 1;
  puts("PASS: 11 native Pi5 BSR/callee-pop/RTS guard positive and negative cases");
  return 0;
}
