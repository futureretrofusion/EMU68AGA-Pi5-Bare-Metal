#include "pi5_usb_pi4_dma_fdt_v137.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned passed,failed;
#define CK(x) do{if(x)passed++;else{failed++;printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
int main(int argc,char**argv){
 if(argc!=2)return 2;
 FILE*f=fopen(argv[1],"rb");if(!f)return 3;
 uint8_t d[2048]={0};size_t n=fread(d,1,sizeof(d),f);fclose(f);
 CK(n>70u);
 uint64_t cpu=9,bus=9,size=9;
 int rc=pi5_usb_pi4_dma_from_fdt_v137(d,&cpu,&bus,&size); printf("FDT rc=%d\n",rc); CK(rc==0);
 CK(cpu==0u && bus==UINT64_C(0x1000000000) && size==UINT64_C(0x1000000000));
 CK(pi5_usb_pi4_dma_from_fdt_v137(d,&cpu,&bus,0)<0);
 uint8_t z[2048];memcpy(z,d,n);z[0]=0u;
 CK(pi5_usb_pi4_dma_from_fdt_v137(z,&cpu,&bus,&size)<0);
 memcpy(z,d,n);z[36]=0xffu;z[37]=0xffu;z[38]=0xffu;z[39]=0xffu;
 CK(pi5_usb_pi4_dma_from_fdt_v137(z,&cpu,&bus,&size)<0);
 printf("Pi5 RP1 native PCIe second dma-ranges FDT: %u PASS / %u FAIL\n",
        passed,failed);
 return !!failed;
}
