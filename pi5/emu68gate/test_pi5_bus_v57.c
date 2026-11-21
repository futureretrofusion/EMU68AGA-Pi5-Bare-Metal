/* Pure host tests for Pi5 v57 no-writeback open C-bus decoder.
 * Uses actual ARM64 opcode words emitted from the owned Kickstart ROM
 * at F803D4-F80406 by original EMU68 AGA119 JIT under QEMU.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
extern int pi5_bus_decode_v57(uint32_t,uint64_t,uint64_t,uint64_t[31],uint64_t*);
#define READ_ESR UINT64_C(0x96000007)
#define WRITE_ESR UINT64_C(0x96000047)
static void check(uint32_t ins,int rn,uint64_t base,uint64_t far,
                   uint64_t esr,int rt,uint64_t expect,int result) {
 uint64_t x[31],v=0x1234567812345678ull;
 for(int i=0;i<31;i++)x[i]=(uint64_t)(0x12345+i);
 x[rn]=base;
 uint64_t previous=x[rt==31?0:rt];
 int ok=pi5_bus_decode_v57(ins,esr,far,x,&v);
 if(ok!=result) {
   printf("FAIL op=%08x far=%08llx result=%d expected=%d\n",
           ins,(unsigned long long)far,ok,result);
   assert(ok==result);
 }
 assert(x[rn]==base); /* No post/pre-index writeback in supported forms. */
 if(result && !(esr&64u) && rt!=31) assert(x[rt]==expect);
 if(!result && rt!=31 && rt!=rn)assert(x[rt]==previous);
 if(result && (esr&64u)) assert(v==0);
}
int main(void) {
 const uint64_t host=0x00cbf09aull;
 /* Real emitted ROM operations, guest slow RAM ends at C7FFFF. */
 check(0x78d8222bu,17,host,host-126u,READ_ESR,11,0xffffffffu,1); /* LDURSH -126 */
 check(0x78582229u,17,host,host-126u,READ_ESR,9, 0xffffu,1); /* LDURH -126 */
 check(0x79c00227u,17,host,host,READ_ESR,7,0xffffffffu,1); /* LDRSH */
 check(0x79c001a4u,13,host,host,READ_ESR,4,0xffffffffu,1);
 check(0x780001bfu,13,host,host,WRITE_ESR,31,0,1); /* STURH WZR */
 check(0x78000224u,17,host,host,WRITE_ESR,4,0,1); /* STURH */
 check(0x780001eau,15,host,host,WRITE_ESR,10,0,1);
 check(0x79400229u,17,host,host,READ_ESR,9,0xffffu,1); /* LDRH */
 check(0x794001a6u,13,host,host,READ_ESR,6,0xffffu,1);
 check(0x780001aau,13,host,host,WRITE_ESR,10,0,1);
 check(0x780001a8u,13,host,host,WRITE_ESR,8,0,1);
 check(0x78000226u,17,host,host,WRITE_ESR,6,0,1);
 check(0x79400225u,17,host,host,READ_ESR,5,0xffffu,1);
 check(0x78000229u,17,host,host,WRITE_ESR,9,0,1);
 /* Reject addresses inside REAL Slow RAM, custom registers and Gayle. */
 check(0x78d8222bu,17,0x00c3f09au,0x00c3f01cu,READ_ESR,11,0,0);
 check(0x78d8222bu,17,0x00dff09au,0x00dff01cu,READ_ESR,11,0,0);
 check(0x78d8222bu,17,0x00da809au,0x00da801cu,READ_ESR,11,0,0);
 /* Guard base, EL1 syndrome and direction. */
 check(0x78d8222bu,17,host,host-124u,READ_ESR,11,0,0);
 check(0x78d8222bu,17,host,host-126u,WRITE_ESR,11,0,0);
 check(0x78d8222bu,17,host,host-126u,UINT64_C(0x96000006),11,0,0);
 check(0x78d8222bu,17,host,host-126u,UINT64_C(0x92000007),11,0,0);
 /* Indexing forms not supported: no silent base writeback loss. */
 check(0x78000424u,17,host,host,WRITE_ESR,4,0,0);
 check(0x78000c24u,17,host,host,WRITE_ESR,4,0,0);
 /* 32-bit store and unrelated opcodes must not be swallowed. */
 check(0xb9000213u,16,host,host,WRITE_ESR,19,0,0);
 check(0xd503201fu,17,host,host,READ_ESR,31,0,0);
 puts("PASS: 14 real Kickstart JIT halfword forms recognized");
 puts("PASS: correct signed/unsigned absent-bus values and ignored writes");
 puts("PASS: true 512K Slow RAM, custom and Gayle protected from trapping");
 puts("PASS: unknown and pre/post-index forms rejected (no silent register corruption)");
 return 0;
}
