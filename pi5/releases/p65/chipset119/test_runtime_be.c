/* SPDX-License-Identifier: GPL-2.0-only
 * Minimal freestanding big-endian ARM64 runtime for REAL PiStormAGA core,
 * solely used by qemu-aarch64_be integration test.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
static uint8_t heap[5u*1024u*1024u] __attribute__((aligned(64)));
static size_t heap_used;
void *memset(void *p,int value,size_t len){
    uint8_t *q=(uint8_t*)p;
    for(size_t i=0;i<len;i++)q[i]=(uint8_t)value;
    return p;
}
void *memcpy(void *dest,const void *src,size_t len){
    uint8_t *d=dest;const uint8_t *s=src;
    for(size_t i=0;i<len;i++)d[i]=s[i];
    return dest;
}
void *memmove(void *dest,const void *src,size_t len){
    uint8_t *d=dest;const uint8_t *s=src;
    if(d>s)for(size_t i=len;i;i--)d[i-1]=s[i-1];
    else for(size_t i=0;i<len;i++)d[i]=s[i];
    return dest;
}
int memcmp(const void *a,const void *b,size_t len){
    const uint8_t *x=a,*y=b;
    for(size_t i=0;i<len;i++)if(x[i]!=y[i])return x[i]-y[i];
    return 0;
}
void *malloc(size_t n){
    size_t off=(heap_used+63u)&~(size_t)63;
    if(n>sizeof(heap)-off)return NULL;
    heap_used=off+n;
    return heap+off;
}
void *calloc(size_t count,size_t size) {
    if(size && count>((size_t)-1)/size)return NULL;
    size_t n=count*size;
    void *p=malloc(n);
    if(p)memset(p,0,n);
    return p;
}
void free(void *p){(void)p;}
void vkprintf(const char *f,va_list a){(void)f;(void)a;}
static long syscall6(long n,long a,long b,long c) {
    register long x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c,x8 asm("x8")=n;
    __asm__ volatile("svc #0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory","cc");
    return x0;
}
void pi5_print(const char *s) {
    size_t n=0;while(s[n])n++;
    (void)syscall6(64,1,(long)(uintptr_t)s,(long)n);
}
void pi5_print_hex(uint32_t x) {
    char buf[11]={'0','x','0','0','0','0','0','0','0','0','\n'};
    static const char dig[]="0123456789ABCDEF";
    for(int i=0;i<8;i++)buf[9-i]=dig[(x>>(i*4))&15];
    (void)syscall6(64,1,(long)(uintptr_t)buf,11);
}

/* QEMU Linux-user only: read the user's actual SysInfo ADF from Studio
 * without embedding media in the git source or guest bare-metal kernel.
 */
int pi5_load_real_adf(uint8_t *dest,uint32_t n) {
    static const char path[]="/home/fff2025/Downloads/SysInfo.adf";
    register long fd_x0 asm("x0")=-100;
    register long path_x1 asm("x1")=(long)(uintptr_t)path;
    register long flags_x2 asm("x2")=0;
    register long mode_x3 asm("x3")=0;
    register long nr_x8 asm("x8")=56;
    __asm__ volatile("svc #0":"+r"(fd_x0):
                     "r"(path_x1),"r"(flags_x2),"r"(mode_x3),"r"(nr_x8):
                     "memory","cc");
    long fd=fd_x0;
    if(fd<0 || n!=901120u)return -1;
    uint32_t off=0;
    while(off<n) {
        register long a0 asm("x0")=fd;
        register long a1 asm("x1")=(long)(uintptr_t)(dest+off);
        register long a2 asm("x2")=(long)(n-off);
        register long a8 asm("x8")=63;
        __asm__ volatile("svc #0":"+r"(a0):"r"(a1),"r"(a2),"r"(a8):
                         "memory","cc");
        if(a0<=0)return -2;
        off+=(uint32_t)a0;
    }
    if(dest[0]!='D'||dest[1]!='O'||dest[2]!='S'||dest[3]!=0)return -3;
    if(dest[880u*512u]!=0||dest[880u*512u+3u]!=2)return -4;
    register long a0 asm("x0")=fd;
    register long a8 asm("x8")=57;
    __asm__ volatile("svc #0":"+r"(a0):"r"(a8):"memory","cc");
    return 0;
}
