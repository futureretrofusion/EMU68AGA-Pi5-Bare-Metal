/* SPDX-License-Identifier: GPL-2.0-only
 * Pi5-only bounded heap for the genuine AGA119 core. BE MMU has mapped the
 * physical 40-48MiB region RW/NX with a separate 68K Chip RAM at 32MiB.
 * All allocations are monotonic during one diagnostic boot.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#define HEAP_START ((uintptr_t)0x02800000)
#define HEAP_CAPACITY ((size_t)0x00800000)
static size_t heap_used;
void *memset(void *d,int val,size_t n) {
    unsigned char *p=d;while(n--)*p++=(unsigned char)val;return d;
}
void *memcpy(void *restrict d,const void *restrict s,size_t n) {
    unsigned char *a=d;const unsigned char*b=s;while(n--)*a++=*b++;return d;
}
void *memmove(void *d,const void *s,size_t n) {
    unsigned char *a=d;const unsigned char*b=s;
    if(a>b){while(n){--n;a[n]=b[n];}}
    else {for(size_t i=0;i<n;i++)a[i]=b[i];}
    return d;
}
int memcmp(const void *a,const void *b,size_t n) {
    const unsigned char *x=a,*y=b;
    for(size_t i=0;i<n;i++)if(x[i]!=y[i])return (int)x[i]-(int)y[i];
    return 0;
}
void *malloc(size_t n) {
    const size_t at=(heap_used+63u)&~(size_t)63u;
    if(at>HEAP_CAPACITY || n>HEAP_CAPACITY-at)return 0;
    heap_used=at+n;return (void*)(HEAP_START+at);
}
void *calloc(size_t count,size_t size) {
    if(size && count>SIZE_MAX/size)return 0;
    size_t n=count*size;void *p=malloc(n);
    if(p)memset(p,0,n);
    return p;
}
void free(void *p) {(void)p;}

void vkprintf(const char *format,va_list args){(void)format;(void)args;}
