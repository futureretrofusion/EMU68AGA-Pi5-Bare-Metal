/* SPDX-License-Identifier: GPL-2.0-only
 * Freestanding StormAGA malloc/calloc/free/log-format compatibility.
 * No second heap: original upstream Emu68 TLSF is the ONLY allocator.
 */
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include "tlsf.h"
#include "support.h"
extern void *memset(void*,int,size_t);
void *malloc(size_t n){return tlsf_malloc(tlsf,n?n:1u);}
void *calloc(size_t count,size_t size){
    if(size && count>SIZE_MAX/size)return NULL;
    const size_t n=count*size;
    void *p=tlsf_malloc(tlsf,n?n:1u);
    if(p)memset(p,0,n);
    return p;
}
void free(void *p){if(p)tlsf_free(tlsf,p);}
struct fmt_buf {char *out;size_t cap,used;};
static void fmt_putc(void *v,char chr){
    struct fmt_buf *b=(struct fmt_buf *)v;
    if(b->cap && b->used+1u<b->cap)b->out[b->used]=chr;
    ++b->used;
}
int vsnprintf(char *out,size_t n,const char *format,va_list args){
    if(!format || (!out && n))return -1;
    struct fmt_buf b={out,n,0u};
    vkprintf_pc(fmt_putc,&b,format,args);
    if(n)out[b.used<n?b.used:n-1u]=0;
    return b.used>INT32_MAX?INT32_MAX:(int)b.used;
}
