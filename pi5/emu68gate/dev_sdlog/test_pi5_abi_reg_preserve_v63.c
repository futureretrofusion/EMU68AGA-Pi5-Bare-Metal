/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
extern int pi5_test_bridge_registers(void*,uint64_t*,uint8_t*,uint8_t*);
extern void pi5_mock_be_guest(void);
int main(void) {
    uint64_t x[11]={0};
    _Alignas(16) uint8_t q[128]={0};
    _Alignas(16) uint8_t report[64]={0};
    int result=pi5_test_bridge_registers((void*)&pi5_mock_be_guest,x,q,report);
    int failures=0;
    for(int i=0;i<11;i++) {
        uint64_t expected=(i==0)?0x1019u:(uint64_t)(0x1020+i-1);
        if(x[i]!=expected) {
            printf("FAIL x%d: actual 0x%llx expected 0x%llx\n",
                19+i,(unsigned long long)x[i],(unsigned long long)expected);
            failures++;
        }
    }
    for(int i=0;i<8;i++) {
        for(int j=0;j<16;j++) {
            uint8_t expect=(uint8_t)(0x18+i);
            if(q[i*16+j]!=expect) {
                if(j==0)printf("FAIL q%d: actual byte 0x%02x expected 0x%02x\n",
                             i+8,q[i*16+j],expect);
                failures++;
            }
        }
    }
    if(result!=0) {printf("FAIL callback returned %d\n",result);failures++;}
    if(failures)return 1;
    puts("PASS LE-to-BE bridge preserved x19-x29 and q8-q15 despite BE JIT clobber");
    return 0;
}
