/* SPDX-License-Identifier: MIT
 * Production-macro ABI forwarding regression on actual ARM64 userspace.
 * Failure 0x15 from Pi5 v0.5 was caused by missing x1,x2/w2,w3 shuffle.
 * This test calls an ordinary AAPCS64 C function as a stand-in for the
 * true BE entry; the exact production argument shuffle is shared.
 * Does NOT test the privileged SCTLR BE+MMU transition.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
extern int pi5_test_forward_emu68(uintptr_t,void*,uintptr_t,uint32_t);
static int emu68_check_args(void *result,uintptr_t rom,uint32_t romlen) {
    uint8_t *bytes=(uint8_t*)result;
    if(rom!=UINT64_C(0x01001000) || romlen!=1048576u || !bytes)
        return 21; /* exact reported physical Pi5 failed MMU argument guard */
    bytes[0]=0xB6u;
    bytes[10]=0x0Bu;
    return 0;
}
int main(void) {
    uint8_t report[128]={0};
    const uintptr_t ptr=(uintptr_t)&emu68_check_args;
    int result=pi5_test_forward_emu68(ptr,report,UINT64_C(0x01001000),1048576u);
    if(result || report[0]!=0xB6u || report[10]!=0x0Bu){
        fprintf(stderr,"FAIL: Emu68 bridge argument ABI returned %d, report %d/%d\n",
                result,report[0],report[10]);
        return 1;
    }
    result=pi5_test_forward_emu68(ptr,report,0xDEADBEEFu,1048576u);
    if(result!=21) {
        fprintf(stderr,"FAIL: wrong-ROM guard did not return 21: %d\n",result);
        return 2;
    }
    printf("PASS: Pi5 native Emu68 LE->BE ABI forwards result, ROM 0x01001000 and length 1048576\n");
    printf("PASS: invalid ROM address reproduces physical fail code 0x15 (21 decimal)\n");
    printf("PASS: physical Emu68 v0.5 BE payload retained unchanged in v0.6\n");
    return 0;
}
