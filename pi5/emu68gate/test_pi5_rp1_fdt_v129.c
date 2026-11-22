#include "pi5_rp1_fdt_v129.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
static unsigned ok,fail;
#define CK(e) do{if(e)ok++;else{fail++;printf("FAIL:%d %s\n",__LINE__,#e);}}while(0)
static uint32_t u32be(const uint8_t *p){
 return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
 ((uint32_t)p[2]<<8)|p[3];
}
int main(int argc,char **argv) {
 if(argc!=2) return 2;
 FILE *f=fopen(argv[1],"rb");
 if(!f)return 3;
 uint8_t b[4096]={0};
 size_t n=fread(b,1,sizeof(b),f);
 fclose(f);
 CK(n>80u && n<sizeof(b));
 CK(u32be(b)==0xd00dfeed);
 pi5_rp1_fdt_usb_v129_t info={0};
 CK(pi5_rp1_fdt_usb_v129(b,&info)==0);
 CK(info.rp1_nodes==1u);
 CK(info.dwc3_usb_nodes==2u);
 CK(info.usb0_named==1u && info.usb1_named==1u);
 CK(pi5_rp1_fdt_usb_v129(NULL,&info)<0);
 CK(pi5_rp1_fdt_usb_v129(b,NULL)<0);
 uint8_t tmp[4096]={0};
 memcpy(tmp,b,n);
 tmp[0]=0;
 CK(pi5_rp1_fdt_usb_v129(tmp,&info)<0);
 memcpy(tmp,b,n);tmp[4]=0xff;tmp[5]=0xff;tmp[6]=0xff;tmp[7]=0xff;
 CK(pi5_rp1_fdt_usb_v129(tmp,&info)<0);
 memcpy(tmp,b,n);tmp[11]=3; /* misaligned structure offset */
 CK(pi5_rp1_fdt_usb_v129(tmp,&info)<0);
 memcpy(tmp,b,n);tmp[35]=0xff; /* huge strings length */
 CK(pi5_rp1_fdt_usb_v129(tmp,&info)<0);
 printf("Pi5 RP1 USB FDT bounded discovery: %u PASS / %u FAIL\n",ok,fail);
 return fail!=0;
}
