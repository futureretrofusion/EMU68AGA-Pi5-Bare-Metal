/* Pure host tests for Pi5 v61 no-writeback open C-bus decoder.
 * Uses actual ARM64 opcode words emitted from the owned Kickstart ROM
 * at F803D4-F80406 by original EMU68 AGA119 JIT under QEMU.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
extern int pi5_bus_decode_v61(uint32_t,uint64_t,uint64_t,uint64_t[31],uint64_t*);
volatile uint32_t pi5_fast_ram_size_v81=320u<<20;
#define READ_ESR UINT64_C(0x96000007)
#define WRITE_ESR UINT64_C(0x96000047)
static void check(uint32_t ins,int rn,uint64_t base,uint64_t far,
                   uint64_t esr,int rt,uint64_t expect,int result) {
 uint64_t x[31],v=0x1234567812345678ull;
 for(int i=0;i<31;i++)x[i]=(uint64_t)(0x12345+i);
 x[rn]=base;
 uint64_t previous=x[rt==31?0:rt];
 int ok=pi5_bus_decode_v61(ins,esr,far,x,&v);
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
 /* v85 hardware: 0x96000007 READ of odd absent C-bus $DC003F.
  * Verify exact real AArch64 encodings emitted by GNU AArch64 assembler,
  * not invented instruction encodings or permissive access bypass.
  */
 check(0x3940fda8u,13,0x00dc0000u,0x00dc003fu,READ_ESR,8,0xffu,1); /* LDRB imm+63 */
 check(0x3843f1a9u,13,0x00dc0000u,0x00dc003fu,READ_ESR,9,0xffu,1); /* LDURB +63 */
 check(0x385f01aeu,13,0x00dc004fu,0x00dc003fu,READ_ESR,14,0xffu,1); /* LDURB -16 */
 check(0x394001acu,13,0x00dc003fu,0x00dc003fu,READ_ESR,12,0xffu,1); /* LDRB no offset */
 check(0x384001afu,13,0x00dc003fu,0x00dc003fu,READ_ESR,15,0xffu,1); /* LDURB +0 */
 check(0x3900fdaau,13,0x00dc0000u,0x00dc003fu,WRITE_ESR,10,0,1);  /* STRB +63 */
 check(0x3803f1abu,13,0x00dc0000u,0x00dc003fu,WRITE_ESR,11,0,1);  /* STURB +63 */
 check(0x390001bfu,13,0x00dc003fu,0x00dc003fu,WRITE_ESR,31,0,1); /* STRB WZR */
 /* Actual original Emu68 translator emits these A64 forms for
  * m68k "move.b (a0),d0" and "move.b 63(a0),d0".
  * A64 code was captured BE and byte-swapped for instruction decoding. */
 check(0x39c001a4u,13,0x00dc003fu,0x00dc003fu,READ_ESR,4,0xffffffffu,1);
 check(0x38c3f1a7u,13,0x00dc0000u,0x00dc003fu,READ_ESR,7,0xffffffffu,1);
 check(0x39c001a4u,13,0x00dc003fu,0x00dc003fu,WRITE_ESR,4,0,0);
 check(0x38c3f1a7u,13,0x00da8000u,0x00da803fu,READ_ESR,7,0,0);
 check(0x398001a4u,13,0x00dc003fu,0x00dc003fu,READ_ESR,4,0,0); /* Xt sign form unsupported */
 /* Negative: wrong FAR, direction, physical Slow RAM and MMIO remain fatal. */
 check(0x3940fda8u,13,0x00dc0000u,0x00dc003eu,READ_ESR,8,0,0);
 check(0x3940fda8u,13,0x00dc0000u,0x00dc003fu,WRITE_ESR,8,0,0);
 check(0x3900fdaau,13,0x00dc0000u,0x00dc003fu,READ_ESR,10,0,0);
 check(0x3940fda8u,13,0x00c00000u,0x00c0003fu,READ_ESR,8,0,0);
 check(0x3940fda8u,13,0x00da8000u,0x00da803fu,READ_ESR,8,0,0);
 check(0x3940fda8u,13,0x00dff000u,0x00dff03fu,READ_ESR,8,0,0);
 check(0x3940fda8u,13,0x00e00000u,0x00e0003fu,READ_ESR,8,0,0);
 check(0x3940fda8u,13,0x00dc0000u,0x00dc003fu,UINT64_C(0x96000006),8,0,0);
 check(0x3940fda8u,13,0x00dc0000u,0x00dc003fu,UINT64_C(0x92000007),8,0,0);
 /* Negative: unknown register-indexed and indexing-writeback forms. */
 check(0x386969a8u,13,0x00dc003fu,0x00dc003fu,READ_ESR,8,0,0);
 check(0x3843fda9u,13,0x00dc0000u,0x00dc003fu,READ_ESR,9,0,0);
 /* Preserve halfword alignment rejection even if byte reads are odd-safe. */
 check(0x794001a6u,13,0x00dc003fu,0x00dc003fu,READ_ESR,6,0,0);
 puts("PASS v87 genuine EMU68 signed and unsigned AArch64 byte load/store encodings at hardware FAR $DC003F");
 puts("PASS v87 rejects false FAR, direction, real RAM, Gayle, custom, ROM and unsafe forms");
 puts("PASS: 14 real Kickstart JIT halfword forms recognized");
 puts("PASS: correct signed/unsigned absent-bus values and ignored writes");
 puts("PASS: true 512K Slow RAM, custom and Gayle protected from trapping");
 puts("PASS: unknown and pre/post-index forms rejected (no silent register corruption)");
 return 0;
}
