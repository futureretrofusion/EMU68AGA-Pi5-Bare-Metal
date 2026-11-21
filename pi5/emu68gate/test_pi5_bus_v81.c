/* Native Pi5 Fast RAM end-of-range open-bus decoder tests.
 * F9E844 actual JIT emits LDUR W22,[X13,#4] = 0xB84041B6.
 * Unpopulated region must read 0xFFFFFFFF, ignore writes, and never
 * be confused with real 32MiB Fast RAM, chipset MMIO or arbitrary VA.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
volatile uint32_t pi5_fast_ram_size_v81=320u<<20;
extern int pi5_bus_decode_v61(uint32_t, uint64_t, uint64_t,
                              uint64_t[31], uint64_t*);
static int t(uint32_t ins,uint64_t esr,uint64_t base,uint64_t far,
             int rt,int ok,uint64_t value) {
    uint64_t x[31],retval=0xbabcdeafccddeeffULL;
    for(int i=0;i<31;i++)x[i]=0x1234500ULL+(unsigned)i;
    const int rn=(ins>>5)&31;
    x[rn]=base;
    uint64_t old=x[rt];
    int actual=pi5_bus_decode_v61(ins,esr,far,x,&retval);
    if(actual!=ok || (ok && x[rn]!=base && rn!=rt) ||
       (ok && !(esr&0x40) && x[rt]!=value) ||
       (!ok && x[rt]!=old) ||
       (ok && (esr&0x40) && retval!=0)) {
        printf("FAIL ins=%08x esr=%llx base=%llx far=%llx ok=%d wanted=%d rt=%d got=%llx\\n",
            ins,(unsigned long long)esr,(unsigned long long)base,
            (unsigned long long)far,actual,ok,rt,
            (unsigned long long)x[rt]);
        return 1;
    }
    return 0;
}
int main(void) {
    const uint64_t base=0x1c000000;
    const uint64_t read=0x96000006, write=0x96000046;
    int e=0;
    /* Actual exact AArch64 opcode from original EMU68 Kickstart ROM JIT */
    e+=t(0xb84041b6,read,base,base+4,22,1,0xffffffffULL);
    e+=t(0xb94001b4,read,base,base,20,1,0xffffffffULL);
    /* Actual native F9E84A NOT.L A0 codegen uses W4/X13 for both. */
    e+=t(0xb94001a4,read,base,base,4,1,0xffffffffULL);
    e+=t(0xb90001a4,write,base,base,4,1,0);

    e+=t(0xb94005b6,read,base,base+4,22,1,0xffffffffULL);
    e+=t(0xb80041b6,write,base,base+4,22,1,0);
    e+=t(0xb90001b4,write,base,base,20,1,0);
    e+=t(0xb90005b6,write,base,base+4,22,1,0);
    e+=t(0xb84041b6,read|1,base,base+4,22,1,0xffffffffULL);
    /* Fatal if inside genuine Fast RAM or >1MiB beyond its limit. */
    e+=t(0xb84041b6,read,base-4,base,22,1,0xffffffffULL);
    e+=t(0xb84041b6,read,base-0x400000,base-0x400000+4,22,0,0);
    e+=t(0xb84041b6,read,base+0x100000,base+0x100004,22,0,0);
    /* Strict syndrome, offset, direction and alignment rejection. */
    e+=t(0xb84041b6,write,base,base+4,22,0,0);
    e+=t(0xb80041b6,read,base,base+4,22,0,0);
    e+=t(0xb84041b6,0x92000006,base,base+4,22,0,0);
    e+=t(0xb84041b6,read,base,base+8,22,0,0);
    e+=t(0xb84041b6,read,base,base+3,22,0,0);
    e+=t(0xb84041b6,0x96000005,base,base+4,22,0,0);
    e+=t(0xf94005b6,read,base,base+4,22,0,0); /* 64bit LDR */
    e+=t(0xb84045b6,read,base,base+4,22,0,0); /* signed indexed form */
    e+=t(0x794001b6,0x96000006,base,base,22,0,0); /* 16bit rejected */
    /* Preserve all old C-space rules: it remains strictly 16bit. */
    e+=t(0xb94001b4,0x96000007,0x00cbf09a,0x00cbf09a,20,0,0);
    /* Ensure dynamically selected fallback size changes ONLY the
     * actual open-bus boundary, not earlier real RAM. */
    static const uint32_t fallback[]={256u<<20,192u<<20,128u<<20};
    for(unsigned i=0;i<3u;i++) {
        pi5_fast_ram_size_v81=fallback[i];
        const uint64_t boundary=0x08000000u+(uint64_t)fallback[i];
        e+=t(0xb84041b6,read,boundary,boundary+4u,22,1,0xffffffffULL);
        e+=t(0xb84041b6,read,0x1c000000,0x1c000004,22,0,0);
    }
    if(e) return 1;
    puts("PASS Pi5 v81: 28 native fast-RAM boundary open-bus decoder scenarios");
    puts("PASS exact Kickstart F9E844 LDUR W22,[X13,#4] native JIT encoding");
    puts("PASS absent memory read floats high; writes are ignored; genuine RAM/MMIO protected");
    return 0;
}
