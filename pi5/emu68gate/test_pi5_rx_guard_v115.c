/* SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <stdio.h>
#include "pi5_jit_rx_guard_v115.h"
static unsigned checks,failures;
static void check(int observed,int expected,const char *what) {
 checks++;if(observed!=expected){failures++;printf("FAIL %s\n",what);}
}
int main(void) {
 check(pi5_v115_rx_target_ok(UINT64_C(0x1020000000)),1,"first RX word");
 check(pi5_v115_rx_target_ok(UINT64_C(0x1020000004)),1,"second RX word");
 check(pi5_v115_rx_target_ok(UINT64_C(0x10201ffffc)),1,"last RX word");
 check(pi5_v115_rx_target_ok(UINT64_C(0x1020200000)),0,"end RX");
 check(pi5_v115_rx_target_ok(UINT64_C(0x101fffffff)),0,"before RX");
 check(pi5_v115_rx_target_ok(UINT64_C(0x1020000001)),0,"misaligned");
 check(pi5_v115_rx_target_ok(UINT64_C(0x20000000)),0,"RW alias not RX");
 check(pi5_v115_rx_target_ok(UINT64_C(0x8b5000)),0,"BE data LR not RX");
 check(pi5_v115_rx_target_ok(UINT64_C(0x7ff0000000000000)),0,"ELR infinity");
 check(pi5_v115_rx_target_ok(UINT64_C(0xaa00001020000000)),0,"tagged pointer");
 check(pi5_v115_rx_target_ok(UINT64_C(0)),0,"null pointer");
 printf("v115 Pi5 strict native RX pointer guard: %u checks %u fails\n",checks,failures);
 return failures?1:0;
}
