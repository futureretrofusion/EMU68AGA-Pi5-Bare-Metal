/* SPDX-License-Identifier: MIT
 * Pi5 firmware FDT chosen ROM preload regression. Host read-only test.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "kick_fdt.h"
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    FILE *f=fopen(argv[1],"rb");
    if(!f)return 3;
    if(fseek(f,0,SEEK_END)!=0){fclose(f);return 4;}
    long n=ftell(f);
    if(n<40||n>65536||fseek(f,0,SEEK_SET)!=0){fclose(f);return 5;}
    uint8_t *dtb=(uint8_t*)malloc((size_t)n);
    if(!dtb){fclose(f);return 6;}
    if(fread(dtb,1,(size_t)n,f)!=(size_t)n){
        fclose(f);free(dtb);return 7;
    }
    fclose(f);
    uint64_t start=0,end=0;
    if(pi5_fdt_initrd(dtb,&start,&end)!=0 ||
       start!=UINT64_C(0x01000000) ||
       end!=UINT64_C(0x01100000)) {
        printf("FAIL: incorrect ROM physical preload %llX..%llX\n",
               (unsigned long long)start,(unsigned long long)end);
        free(dtb);return 8;
    }
    dtb[0]^=0xffu;
    if(pi5_fdt_initrd(dtb,&start,&end)==0){
        puts("FAIL: corrupt firmware FDT accepted");
        free(dtb);return 9;
    }
    free(dtb);
    puts("PASS: actual Pi5 firmware FDT parser identifies 1MiB ROM at 16MiB");
    puts("PASS: malformed DTB rejected rather than guessing physical address");
    return 0;
}
