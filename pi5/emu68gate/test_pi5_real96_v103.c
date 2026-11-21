#include <stdint.h>
#include <stdio.h>
#include <string.h>
uint64_t Load96bit(uintptr_t ignored, uintptr_t base);
void Store96bit(uint64_t value, uintptr_t base);
int main(void) {
    const uint64_t cases[]={0x3ff0000000000000ULL,0xbff0000000000000ULL,
       0x3fe0000000000000ULL,0x4008000000000000ULL,
       0x4024000000000000ULL,0x3fd5555555555555ULL,
       0x4059000000000000ULL,0x0000000000000000ULL,
       0x8000000000000000ULL};
    uint64_t buffer[4]={0};
    unsigned n=0,failed=0;
    for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);i++){
       memset(buffer,0xa5,sizeof(buffer));
       uintptr_t base=(uintptr_t)&buffer[1];
       Store96bit(cases[i],base);
       uint64_t r=Load96bit(0,base);
       ++n;
       if(r!=cases[i]) {
           ++failed;
           printf("FAIL %u: input=%016llx roundtrip=%016llx\n",i,
                (unsigned long long)cases[i],(unsigned long long)r);
       }
    }
    printf("Real EMU68 96bit BE converters: %u passed, %u failed\n",n-failed,failed);
    return (int)!!failed;
}
