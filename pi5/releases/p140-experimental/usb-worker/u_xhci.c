/* SPDX-License-Identifier: GPL-2.0-only
 * xHCI host for the Raspberry Pi 5 (two Synopsys DWC3 cores in the RP1), polled, MMU off, little endian.
 * Based on the H6 build's h6_xhci.c, extended with: two controllers, 64-bit bus addresses, devices behind
 * hubs (route string, transaction translator), bulk endpoints and removal of single devices. */
#include "support.h"
#include "u_xhci.h"
typedef volatile uint32_t vu32;
typedef struct { vu32 *t; uint16_t i,n; uint8_t c; } ring_t;
struct mem {                                     /* everything the controller reads or writes */
    vu32 dcbaa[512],cmdr[1024],evtr[1024],inctx[1024],dev[XSLOTS+1u][512],ep0[XSLOTS+1u][128],epr[XEPS][256];
    uint8_t buf[XEPS][XBUF],cdata[4096]; vu32 sparr[128],erst[16]; uint8_t spad[32][4096] __attribute__((aligned(4096)));
};
static struct mem mem[XC] __attribute__((aligned(4096)));
struct ep { uint8_t used,slot,dci,type,busy,done,cc,bad; uint32_t len,got; ring_t r; };
struct xc {
    uintptr_t op,rt,db; unsigned csz,nports,usb3; uint8_t live,dead; unsigned evi; uint8_t evc;
    ring_t cr,r0[XSLOTS+1u]; struct ep ep[XEPS]; xslot_t si[XSLOTS+1u]; uint8_t open[XSLOTS+1u],entries[XSLOTS+1u];
    struct { int cmd,cc; unsigned slot; int c0,cc0; unsigned res,s0; } ev;
};
static struct xc X[XC];
uint64_t u_dma_cpu,u_dma_bus; volatile uint32_t xhc_stat_cc[XC],xhc_stat_bad[XC];
uint64_t u_now(void){ uint64_t t; __asm__ volatile("isb; mrs %0,cntvct_el0":"=r"(t)); return t; }
uint64_t u_hz(void){ uint64_t f; __asm__ volatile("mrs %0,cntfrq_el0":"=r"(f)); return f?f:54000000u; }
void u_us(unsigned n){ const uint64_t e=u_now()+u_hz()*n/1000000u; while(u_now()<e){} }
void u_ms(unsigned n){ const uint64_t e=u_now()+u_hz()*n/1000u; do u_pump(); while(u_now()<e); }
static void wmb(void){ __asm__ volatile("dsb sy":::"memory"); }
static uint32_t rd(uintptr_t a){ const uint32_t v=*(vu32*)a; wmb(); return v; }
static void wr(uintptr_t a,uint32_t v){ wmb(); *(vu32*)a=v; wmb(); }
static uint64_t bus(const volatile void *p){ return (uint64_t)(uintptr_t)p-u_dma_cpu+u_dma_bus; }
static void wr64(uintptr_t a,uint64_t v){ wr(a,(uint32_t)v); wr(a+4u,(uint32_t)(v>>32)); }
static void ptr(vu32 *w,uint64_t v){ w[0]=(uint32_t)v; w[1]=(uint32_t)(v>>32); }
static void zero(volatile void *p,unsigned n){ vu32 *w=(vu32*)p; for(n/=4u;n;n--)*w++=0; }
static int until(uintptr_t a,uint32_t mask,uint32_t want,unsigned msec)
{
    const uint64_t e=u_now()+u_hz()*msec/1000u;
    do{ if((rd(a)&mask)==want)return 0; u_pump(); u_us(20); }while(u_now()<e);
    return -1;
}
static void ring_init(ring_t *r,vu32 *t,unsigned n){ zero(t,n*16u); r->t=t; r->i=0; r->n=(uint16_t)n; r->c=1; }
static uint64_t deq(const ring_t *r){ return bus(r->t+4u*r->i)|r->c; }
static void put(ring_t *r,uint64_t a,uint32_t c,uint32_t d)
{
    vu32 *t=r->t+4u*r->i; ptr(t,a); t[2]=c; wmb(); t[3]=d|r->c; wmb();
    if(++r->i==r->n-1u){                                         /* link back to the start, toggle cycle */
        t=r->t+4u*r->i; ptr(t,bus(r->t)); t[2]=0; wmb(); t[3]=(6u<<10)|2u|r->c|((d&(1u<<4))?1u<<4:0u); wmb(); r->i=0; r->c^=1u;
    }
}
static void events(unsigned c)
{
    struct xc *x=&X[c]; if(!x->live)return;
    unsigned n=0;
    for(;;n++){
        vu32 *t=&mem[c].evtr[4u*x->evi]; const uint32_t d=t[3]; if((d&1u)!=x->evc)break;
        wmb(); const uint32_t s=t[2],type=(d>>10)&63u,cc=s>>24,slot=d>>24;
        if(type==33u){ x->ev.cmd=1; x->ev.cc=(int)cc; x->ev.slot=slot; }
        else if(type==32u){
            const unsigned dci=(d>>16)&31u; xhc_stat_cc[c]=cc|(slot<<8)|(dci<<16);
            if(cc!=1u&&cc!=13u)xhc_stat_bad[c]++;
            if(dci==1u){ if(slot==x->ev.s0){ if(cc==13u)x->ev.res=s&0xffffffu; else{ x->ev.c0=1; x->ev.cc0=(int)cc; } } }
            else for(unsigned i=0;i<XEPS;i++){
                struct ep *e=&x->ep[i]; if(!e->used||e->slot!=slot||e->dci!=dci||!e->busy)continue;
                const uint32_t left=s&0xffffffu; e->cc=(uint8_t)cc; e->got=left<e->len?e->len-left:0u; e->busy=0; e->done=1; break;
            }
        }
        if(++x->evi==256u){ x->evi=0; x->evc^=1u; }
        if((n&63u)==63u)wr64(x->rt+0x38u,bus(&mem[c].evtr[4u*x->evi])|8u);
    }
    if(n)wr64(x->rt+0x38u,bus(&mem[c].evtr[4u*x->evi])|8u);
}
void xhc_poll(void){ for(unsigned c=0;c<XC;c++)events(c); }
static int command(unsigned c,uint64_t a,uint32_t d)
{
    struct xc *x=&X[c]; if(!x->live||x->dead)return -1;
    x->ev.cmd=0; put(&x->cr,a,0,d); wr(x->db,0);
    const uint64_t e=u_now()+u_hz()*2u; do{ events(c); if(x->ev.cmd)return x->ev.cc==1?(int)x->ev.slot:-x->ev.cc; u_pump(); }while(u_now()<e);
    x->dead=1; return -100;
}
static vu32 *ictx(unsigned c,unsigned n){ return mem[c].inctx+n*X[c].csz/4u; }
static void set_deq(unsigned c,unsigned slot,unsigned dci,const ring_t *r){ command(c,deq(r),(16u<<10)|(dci<<16)|(slot<<24)); }

int xhc_start(unsigned c,uintptr_t base)
{
    struct xc *x=&X[c]; struct mem *m=&mem[c];
    x->live=0; const uint32_t c0=rd(base); if((c0&0xffu)<0x20u||(c0>>16)<0x90u||(c0>>16)>0x200u)return -2;
    x->op=base+(c0&0xffu); x->rt=base+(rd(base+0x18u)&~31u); x->db=base+(rd(base+0x14u)&~3u);
    const uint32_t s1=rd(base+4u),s2=rd(base+8u),h1=rd(base+0x10u); x->csz=h1&4u?64u:32u;
    const unsigned sp=(((s2>>21)&31u)<<5)|(s2>>27); if(sp>32u)return -3;
    if(!(rd(x->op+8u)&1u))return -4;                                       /* 4 KB pages */
    wr(x->op,rd(x->op)&~1u); if(until(x->op+4u,1u,1u,100u))return -5;
    wr(x->op,2u); u_us(1000); if(until(x->op,2u,0,1000u)||until(x->op+4u,1u<<11,0,1000u))return -6;
    x->nports=s1>>24; if(x->nports>8u)x->nports=8u;
    x->usb3=0;                                                             /* which root ports are USB 3 */
    for(uintptr_t e=base+((h1>>16)<<2),n=0;(h1>>16)&&n<64u;n++){
        const uint32_t v=rd(e); if((v&0xffu)==2u&&(v>>24)>=3u){ const uint32_t p=rd(e+8u); for(unsigned k=0;k<((p>>8)&255u);k++)if((p&255u)+k-1u<8u)x->usb3|=1u<<((p&255u)+k-1u); }
        if(!((v>>8)&255u))break;
        e+=((v>>8)&255u)<<2;
    }
    zero(m,__builtin_offsetof(struct mem,buf)); zero(m->sparr,sizeof(m->sparr)); zero(m->erst,sizeof(m->erst)); zero(m->spad,sizeof(m->spad));
    memset(x->ep,0,sizeof(x->ep)); memset(x->open,0,sizeof(x->open)); memset(&x->ev,0,sizeof(x->ev)); x->dead=0;
    for(unsigned i=0;i<sp;i++)ptr(&m->sparr[2u*i],bus(m->spad[i]));
    if(sp)ptr(m->dcbaa,bus(m->sparr));
    unsigned ns=s1&255u; if(ns>XSLOTS)ns=XSLOTS;
    wr(x->op+0x38u,ns); wr64(x->op+0x30u,bus(m->dcbaa));
    ring_init(&x->cr,m->cmdr,256u); wr64(x->op+0x18u,bus(m->cmdr)|1u);
    x->evi=0; x->evc=1; ptr(m->erst,bus(m->evtr)); m->erst[2]=256u;
    wr(x->rt+0x28u,1u); wr64(x->rt+0x38u,bus(m->evtr)); wr64(x->rt+0x30u,bus(m->erst));
    wr(x->op,1u); if(until(x->op+4u,1u,0,100u))return -7;
    for(unsigned p=0;p<x->nports;p++){ const uint32_t v=xhc_portsc(c,p); if(!(v&(1u<<9)))wr(x->op+0x400u+16u*p,(v&0x4e00c3e9u)|(1u<<9)); }
    x->live=1; u_ms(200); return 0;
}
int xhc_live(unsigned c){ return X[c].live; }
int xhc_dead(unsigned c){ return X[c].live&&(X[c].dead||(rd(X[c].op+4u)&0x1005u)); }
unsigned xhc_ports(unsigned c){ return X[c].live?X[c].nports:0u; }
int xhc_is_usb3(unsigned c,unsigned p){ return (X[c].usb3>>p)&1u; }
uint32_t xhc_portsc(unsigned c,unsigned p){ return rd(X[c].op+0x400u+16u*p); }
#define KEEP 0x4e00c3e9u                 /* a write must not disturb these; change bits and "enabled" clear on 1 */
void xhc_port_ack(unsigned c,unsigned p,uint32_t v){ if(v&(0x7fu<<17))wr(X[c].op+0x400u+16u*p,(v&KEEP)|(v&(0x7fu<<17))); }
int xhc_port_reset(unsigned c,unsigned p,int warm)
{
    const uintptr_t a=X[c].op+0x400u+16u*p; uint32_t v=rd(a);
    if(!(v&1u)&&!warm)return -1;
    wr(a,(v&KEEP)|(warm?1u<<31:1u<<4)); if(until(a,1u<<21,1u<<21,600u))return -2;
    v=rd(a); xhc_port_ack(c,p,v&~(1u<<17)); u_ms(20); v=rd(a);       /* a plug change stays visible */
    if((v&3u)!=3u)return -3;
    return (int)((v>>10)&15u);
}
static void slot_ctx(unsigned c,unsigned s,unsigned entries)
{
    const xslot_t *q=&X[c].si[s]; vu32 *w=ictx(c,1);
    w[0]=q->route|((uint32_t)q->speed<<20)|(q->hub?1u<<26:0u)|((uint32_t)entries<<27);
    w[1]=((uint32_t)q->rport<<16)|((uint32_t)q->nports<<24); w[2]=q->tts|((uint32_t)q->ttp<<8)|((uint32_t)q->ttt<<16); w[3]=0;
}
static void ep0_ctx(unsigned c,unsigned s,unsigned mps)
{
    vu32 *w=ictx(c,2); w[1]=(3u<<1)|(4u<<3)|((uint32_t)mps<<16); ptr(w+2,deq(&X[c].r0[s])); w[4]=8u;
}
int xhc_slot_new(unsigned c,const xslot_t *q,int unaddressed)
{
    struct xc *x=&X[c]; struct mem *m=&mem[c];
    const int s=command(c,0,9u<<10); if(s<=0||s>(int)XSLOTS)return -3;
    x->si[s]=*q; x->open[s]=1; x->entries[s]=1;
    zero(m->inctx,x->csz*33u); zero(m->dev[s],2048u); ring_init(&x->r0[s],m->ep0[s],32u); ptr(&m->dcbaa[2u*(unsigned)s],bus(m->dev[s])); wmb();
    m->inctx[1]=3u; slot_ctx(c,(unsigned)s,1u); ep0_ctx(c,(unsigned)s,q->speed>=SP_SS?512u:q->speed==SP_HS?64u:8u);
    const int r=command(c,bus(m->inctx),(11u<<10)|(unaddressed?1u<<9:0u)|((uint32_t)s<<24));
    if(r<0){ xhc_slot_free(c,(unsigned)s); return r-10; }
    u_ms(10); return s;
}
void xhc_slot_free(unsigned c,unsigned s)
{
    struct xc *x=&X[c]; if(!s||s>XSLOTS||!x->open[s])return;
    for(unsigned i=0;i<XEPS;i++)if(x->ep[i].used&&x->ep[i].slot==s)x->ep[i].used=0;
    command(c,0,(10u<<10)|(s<<24)); x->open[s]=0; ptr(&mem[c].dcbaa[2u*s],0); wmb();
}
int xhc_slot_hub(unsigned c,unsigned s,unsigned nports,unsigned ttt)
{
    struct xc *x=&X[c]; x->si[s].hub=1; x->si[s].nports=(uint8_t)nports; x->si[s].ttt=(uint8_t)ttt;
    zero(mem[c].inctx,x->csz*33u); mem[c].inctx[1]=1u; slot_ctx(c,s,x->entries[s]);
    return command(c,bus(mem[c].inctx),(12u<<10)|(s<<24))<0?-1:0;
}
unsigned xhc_address(unsigned c,unsigned s){ return mem[c].dev[s][3]&255u; }
int xhc_mps0(unsigned c,unsigned s,unsigned mps)
{
    zero(mem[c].inctx,X[c].csz*33u); mem[c].inctx[1]=2u; ep0_ctx(c,s,mps);
    return command(c,bus(mem[c].inctx),(13u<<10)|(s<<24))<0?-1:0;
}
int xhc_ctl(unsigned c,unsigned s,uint8_t rtp,uint8_t rq,uint16_t val,uint16_t idx,uint16_t len,void *data,unsigned msec)
{
    struct xc *x=&X[c]; if(!s||s>XSLOTS||!x->live||!x->open[s]||x->dead||len>4096u)return -1;
    ring_t *r=&x->r0[s]; const unsigned in=rtp>>7; uint8_t *cd=mem[c].cdata,*d=(uint8_t*)data;
    if(!in)for(unsigned i=0;i<len;i++)cd[i]=d[i];
    events(c); x->ev.c0=0; x->ev.res=0; x->ev.s0=s;
    put(r,rtp|(uint32_t)rq<<8|(uint32_t)val<<16|(uint64_t)idx<<32|(uint64_t)len<<48,8u,(2u<<10)|(1u<<6)|((len?(in?3u:2u):0u)<<16));
    if(len)put(r,bus(cd),len,(3u<<10)|(in<<16)|(1u<<2));
    put(r,0,0,(4u<<10)|((len&&in?0u:1u)<<16)|(1u<<5));
    wr(x->db+4u*s,1u);
    const uint64_t e=u_now()+u_hz()*(msec?msec:1000u)/1000u; do{ events(c); if(x->ev.c0)break; u_pump(); }while(u_now()<e);
    if(x->ev.c0&&x->ev.cc0==1){ const unsigned n=len-(x->ev.res<len?x->ev.res:len); for(unsigned i=0;in&&i<n;i++)d[i]=cd[i]; return (int)n; }
    const int cc=x->ev.c0?x->ev.cc0:100;
    command(c,0,((x->ev.c0?14u:15u)<<10)|(1u<<16)|(s<<24)); set_deq(c,s,1u,r);  /* stalled: reset; silent: stop */
    return -cc;
}
static struct ep *EP(int h){ return h<0?0:&X[(unsigned)h/XEPS].ep[(unsigned)h%XEPS]; }
uint8_t *xhc_buf(int h){ return mem[(unsigned)h/XEPS].buf[(unsigned)h%XEPS]; }
int xhc_ep_open(unsigned c,unsigned s,unsigned addr,unsigned attr,unsigned mps,unsigned ival,unsigned burst)
{
    struct xc *x=&X[c]; unsigned i=0; while(i<XEPS&&x->ep[i].used)i++;
    const unsigned type=attr&3u,add=(mps>>11)&3u; mps&=0x7ffu;
    if(i==XEPS||!x->open[s]||!mps||mps>1024u||type<2u)return -1;
    const unsigned in=addr>>7,dci=(addr&15u)*2u+in; unsigned iv=0; struct ep *e=&x->ep[i]; if(dci<2u)return -1;
    if(type==3u){
        if(x->si[s].speed>=SP_HS)iv=ival?(ival>12u?11u:ival-1u):3u;        /* 125 us units, power of two */
        else{ if(!ival)ival=8u; iv=3u; while(ival>1u){ iv++; ival>>=1; } }
        if(x->si[s].speed==SP_HS)burst=add;
    }
    ring_init(&e->r,mem[c].epr[i],64u);
    zero(mem[c].inctx,x->csz*33u); if(dci>x->entries[s])x->entries[s]=(uint8_t)dci;
    mem[c].inctx[1]=1u|(1u<<dci); slot_ctx(c,s,x->entries[s]);
    vu32 *w=ictx(c,1u+dci); w[0]=iv<<16; w[1]=(3u<<1)|((type+(in?4u:0u))<<3)|((burst&15u)<<8)|((uint32_t)mps<<16); ptr(w+2,deq(&e->r));
    w[4]=type==3u?mps*((burst&15u)+1u)*0x10001u:1024u;
    if(command(c,bus(mem[c].inctx),(12u<<10)|(s<<24))<0)return -1;
    memset(e,0,__builtin_offsetof(struct ep,r)); e->used=1; e->slot=(uint8_t)s; e->dci=(uint8_t)dci; e->type=(uint8_t)type;
    e->len=mps>XBUF?XBUF:mps;
    return (int)(c*XEPS+i);
}
int xhc_busy(int h){ const struct ep *e=EP(h); return e&&e->used&&e->busy; }
int xhc_xfer(int h,void *buf,unsigned len)
{
    struct ep *e=EP(h); if(!e||!e->used||e->busy||len>65536u)return -1;
    const unsigned c=(unsigned)h/XEPS; e->len=len; e->done=0; e->busy=1;
    put(&e->r,bus(buf),len,(1u<<10)|(1u<<5)|(1u<<2)); wr(X[c].db+4u*e->slot,e->dci); return 0;
}
int xhc_result(int h,unsigned *got){ struct ep *e=EP(h); if(!e||!e->used)return 4; if(!e->done)return 0; if(got)*got=e->got; return e->cc; }
int xhc_ep_fix(int h)
{
    struct ep *e=EP(h); if(!e||!e->used)return -1;
    const unsigned c=(unsigned)h/XEPS; const uint32_t id=((uint32_t)e->dci<<16)|((uint32_t)e->slot<<24);
    if(e->busy)command(c,0,(15u<<10)|id);                                 /* running: stop. Halted: reset. */
    else command(c,0,(14u<<10)|id);
    events(c); e->busy=0; e->done=0; set_deq(c,e->slot,e->dci,&e->r);
    return 0;
}
int xhc_in(int h,uint8_t *d,unsigned max)
{
    struct ep *e=EP(h); if(!e||!e->used||e->bad)return 0;
    uint8_t *b=xhc_buf(h); unsigned n=0;
    if(e->busy)return 0;
    if(e->done){
        if(e->cc!=1u&&e->cc!=13u){ e->bad=e->cc; return 0; }
        n=e->got>max?max:e->got; for(unsigned k=0;k<n;k++)d[k]=b[k];
    }
    xhc_xfer(h,b,e->len); return (int)n;
}
int xhc_failed(int h){ const struct ep *e=EP(h); return e&&e->used?e->bad:0; }
void xhc_in_fix(int h)
{
    struct ep *e=EP(h); if(!e||!e->used||!e->bad)return;
    const unsigned c=(unsigned)h/XEPS,cc=e->bad; xhc_ep_fix(h);
    if(cc==6u)xhc_ctl(c,e->slot,2,1,0,(uint16_t)((e->dci>>1)|((e->dci&1u)?0x80u:0u)),0,0,200);
    e->bad=0;
}
