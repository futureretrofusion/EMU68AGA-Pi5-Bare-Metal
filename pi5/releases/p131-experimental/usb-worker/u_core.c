/* SPDX-License-Identifier: GPL-2.0-only
 * USB devices for the Pi 5 StormAGA: hubs, keyboards, mice with wheel, gamepads, MIDI, disks.
 * Enumeration and gamepad start-up come from the H6 build (h6_ohci_hid.c), where plug and play is proven;
 * the disk side serves the Pi 4 "FRUM" board, so AmigaOS uses the same usbmass.device. New here: every root
 * port and hub port is watched on its own, so plugging one device never disturbs the others. */
#include "support.h"
#include "u_xhci.h"
#include "u_core.h"
#include "h6_pad.h"
#include "pi5_hid_mouse_v150.h"
#include "pi5_pi4_keyboard_reportid_p111.h"
#include "frf_usb_mass.h"
#define MAXDEV 24u
#define MAXIF 28u
#define MAXPORT 16u
#define NONE 0xffu
enum { K_NONE,K_KBD,K_MOUSE,K_PAD };
struct dev {
    uint8_t used,c,slot,parent,pport,rport,depth,speed,hub,nports,tts,ttp,_p; uint32_t route; uint16_t vid,pid; uint8_t cls; char what[12];
    int hep; uint32_t pend; uint8_t child[MAXPORT],fail[MAXPORT]; uint64_t again[MAXPORT],poll;
};
struct hid { uint8_t used,dev,kind,ifn,rid,ptype,step,led,btn,boot,oaddr,omps; int8_t pad; int in,out; uint8_t last[8]; uint64_t ask,retry; hm_desc map; };
struct midi { uint8_t used,dev; int in,out; uint8_t rx[64],rn,rp; uint8_t q[256]; uint8_t qh,qt; uint64_t retry; };
static struct dev dv[MAXDEV]; static struct hid hi[MAXIF]; static struct midi md[4];
static uint8_t rdev[XC][8],rfail[XC][8]; static uint64_t ragain[XC][8],rpoll; static uintptr_t xbase[XC]; static uint8_t xhave[XC];
struct u_stats u_st; char u_text[8][64];
volatile uint8_t *u_midi; volatile uint32_t *u_frum;
static uint8_t cfg[1024],rdsc[1024],tb[512] __attribute__((aligned(8)));
static int in_pump; static void text(void);
static uint64_t ms_t(unsigned n){ return u_hz()*n/1000u; }
static int ctl(const struct dev *d,uint8_t rt,uint8_t rq,uint16_t v,uint16_t i,uint16_t l,void *p){ return xhc_ctl(d->c,d->slot,rt,rq,v,i,l,p,1000u); }

/* ---- input to the Amiga ---- */
static int mx,my,mw; static uint8_t mbtn,mdirty,kdirty,kmerged[8];
static void mouse_flush(void)
{
    while(mdirty||mx||my){
        const int x=mx>127?127:mx<-127?-127:mx,y=my>127?127:my<-127?-127:my;
        if(!u_out_mouse(mbtn,x,y))return;
        mx-=x; my-=y; mdirty=0;
    }
    if(mw>8)mw=8;
    if(mw<-8)mw=-8;
    while(mw){ if(!u_out_wheel(mw>0))return; mw+=mw>0?-1:1; }
}
static void mouse_buttons(void)
{
    uint8_t b=0; for(unsigned i=0;i<MAXIF;i++)if(hi[i].used)b|=hi[i].btn;
    if(b!=mbtn){ if(mdirty)mouse_flush(); mbtn=b; mdirty=1; }
}
static void moved(struct hid *h,unsigned b,int x,int y,int w)
{
    u_st.mouse++; if(w)u_st.wheel++;
    h->btn=(uint8_t)(b&7u); mouse_buttons(); mx+=x; my+=y; mw+=w; mouse_flush();
}
static void keys_flush(void){ if(kdirty&&u_out_keys(kmerged))kdirty=0; }
static void keys_merge(void)                                  /* all keyboards act as one */
{
    uint8_t r[8]={0}; unsigned n=2;
    for(unsigned i=0;i<MAXIF;i++)if(hi[i].used&&hi[i].kind==K_KBD){
        r[0]|=hi[i].last[0];
        for(unsigned k=2;k<8u;k++){ const uint8_t u=hi[i].last[k]; unsigned q=2; if(u<4u)continue; while(q<n&&r[q]!=u)q++; if(q==n&&n<8u)r[n++]=u; }
    }
    if(kdirty)keys_flush();
    memcpy(kmerged,r,8); kdirty=1; keys_flush();
}
static void report(struct hid *h,uint8_t *r,unsigned n)
{
    if(h->kind==K_KBD){
        if(!p111_pi4_normalize_keyboard_report(r,&n,h->rid)||n<8u||r[1])return;
        for(unsigned i=2;i<8u;i++)if(r[i]>=1u&&r[i]<=3u)return;      /* rollover: not "all keys up" */
        u_st.kbd++; memcpy(h->last,r,8); keys_merge();
    }else if(h->kind==K_MOUSE){
        uint8_t b; int x,y,w;
        if(!h->boot&&hm_decode(&h->map,r,n,&b,&x,&y,&w))moved(h,b,x,y,w);
        else if((h->boot||n==3u||n==4u)&&n>=3u&&!(r[0]&0xe0u))moved(h,r[0],(int8_t)r[1],(int8_t)r[2],n>=4u?(int8_t)r[3]:0);
    }else if(h->kind==K_PAD){
        if(h->ptype==PAD_SHANWAN&&r[0]==5u&&n>=4u){ moved(h,r[1],(int8_t)r[2],(int8_t)r[3],n>=5u?(int8_t)r[4]:0); return; }  /* DYONDER mouse half */
        u_st.pad++; memcpy(u_st.raw,r,8); u_st.rawlen=(uint8_t)n; if(h6_pad_report(h->pad,r,n))h->led=1;
    }
}

/* ---- MIDI: serial bytes <-> USB-MIDI event packets ---- */
/* shared page: 0x10/0x11 head/tail of bytes from the Amiga (0x100..), 0x12/0x13 to the Amiga (0x200..), 0x14 = interfaces present */
static void midi_send(const uint8_t p[4])
{
    for(unsigned i=0;i<4u;i++){ struct midi *m=&md[i]; if(!m->used||m->out<0)continue; const uint8_t h=(uint8_t)(m->qh+4u); if(h==m->qt)continue; for(unsigned k=0;k<4u;k++)m->q[m->qh+k]=p[k]; m->qh=h; }
}
static void midi_byte(uint8_t b)
{
    static uint8_t st,need,n,d[3],sx; uint8_t p[4]={0,0,0,0};
#define SEND(cin,x,y,z) do{ p[0]=(cin); p[1]=(x); p[2]=(y); p[3]=(z); midi_send(p); }while(0)
    if(b>=0xf8u){ SEND(0x0f,b,0,0); return; }
    if(b==0xf0u){ sx=1; st=0; n=1; d[0]=b; d[1]=d[2]=0; return; }
    if(b==0xf7u){ if(sx){ d[n++]=b; for(unsigned k=n;k<3u;k++)d[k]=0; SEND((uint8_t)(4u+n),d[0],d[1],d[2]); } sx=0; n=0; return; }
    if(b>=0x80u){
        sx=0; n=0; st=b; need=b<0xc0u||(b>=0xe0u&&b<0xf0u)||b==0xf2u?2u:(b<0xe0u||b==0xf1u||b==0xf3u)?1u:0u;
        if(!need){ if(b==0xf6u)SEND(0x05,b,0,0); st=0; }
        return;
    }
    if(sx){ d[n++]=b; if(n==3u){ SEND(0x04,d[0],d[1],d[2]); n=0; } return; }
    if(!st)return;
    d[n++]=b; if(n<need)return;
    SEND(st<0xf0u?(uint8_t)(st>>4):need==1u?0x02u:0x03u,st,d[0],need==2u?d[1]:0u); n=0; if(st>=0xf0u)st=0;
}
static void midi_poll(void)
{
    static const uint8_t len[16]={0,0,2,3,3,1,2,3,3,3,3,3,2,2,3,1};
    if(!u_midi)return;
    for(unsigned k=0;k<64u&&u_midi[0x11]!=u_midi[0x10];k++){ const uint8_t t=u_midi[0x11]; midi_byte(u_midi[0x100u+t]); u_midi[0x11]=(uint8_t)(t+1u); u_st.midi_out++; }
    for(unsigned i=0;i<4u;i++){
        struct midi *m=&md[i]; if(!m->used)continue;
        while(m->rp<m->rn){
            const uint8_t *p=m->rx+m->rp; const unsigned l=len[p[0]&15u]; const uint8_t h=u_midi[0x12],t=u_midi[0x13];
            if((uint8_t)(t-h-1u)<l)break;                     /* the Amiga is behind: wait, never drop */
            for(unsigned k=0;k<l;k++)u_midi[0x200u+(uint8_t)(h+k)]=p[1u+k];
            __asm__ volatile("dsb sy":::"memory"); u_midi[0x12]=(uint8_t)(h+l); m->rp=(uint8_t)(m->rp+4u); u_st.midi_in+=l;
        }
        if(m->rp>=m->rn&&m->in>=0){ const int n=xhc_in(m->in,m->rx,64u); m->rp=0; m->rn=(uint8_t)(n>0?n&~3:0); }
        if(m->out>=0&&m->qh!=m->qt&&!xhc_busy(m->out)){
            unsigned g; const int cc=xhc_result(m->out,&g); if(cc>1&&cc!=13&&u_now()<m->retry)continue;
            uint8_t *b=xhc_buf(m->out); unsigned n=0; while(m->qt!=m->qh&&n<64u){ for(unsigned k=0;k<4u;k++)b[n+k]=m->q[m->qt+k]; n+=4u; m->qt=(uint8_t)(m->qt+4u); }
            xhc_xfer(m->out,b,n);
        }
    }
}
/* input keeps flowing while something else waits; only simple transfers in here, never commands */
void u_pump(void)
{
    u_idle(); if(in_pump)return;
    in_pump=1; xhc_poll();
    for(unsigned i=0;i<MAXIF;i++)if(hi[i].used)for(unsigned k=0;k<4u;k++){ uint8_t r[64]; memset(r,0,64); const int n=xhc_in(hi[i].in,r,64u); if(n<=0)break; report(&hi[i],r,(unsigned)n); }
    midi_poll(); keys_flush(); mouse_flush(); in_pump=0;
}

/* ---- disks: Bulk-Only transport, driven step by step so a slow drive never stalls the mouse ---- */
struct host { uint8_t used,dev,ifn,ain,aout; int in,out; };
struct unit { uint8_t used,host,lun,rmb,wp,step,tries,bad,rdb,errs; uint32_t cap,ncap,change; uint64_t next; };
static struct host ho[4]; static struct unit un[FRF_UM_MAX_UNITS];
static struct { uint8_t on,st,host,lun,in,again,sense; int res; uint8_t cb[16]; unsigned cl; uint8_t *p; uint32_t len,got,tag; uint64_t end; } op;
static uint8_t sbuf[64] __attribute__((aligned(64))),dbuf[8192] __attribute__((aligned(8192)));
static uint64_t last_io,sync_at; static uint8_t sync_unit=NONE,umod=1,uwho; static uint8_t fr_on,fr_wr,fr_try; static uint32_t fr_seq,fr_lba,fr_n; static unsigned fr_u;
static uint32_t b32(const uint8_t *p){ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static void op_go(unsigned host,unsigned lun,const uint8_t *cb,unsigned cl,uint8_t *p,uint32_t len,int in,unsigned secs)
{
    memset(&op.cb,0,16); memcpy(op.cb,cb,cl); op.cl=cl; op.on=1; op.st=0; op.host=(uint8_t)host; op.lun=(uint8_t)lun; op.p=p; op.len=len; op.in=(uint8_t)in; op.res=0; op.got=0; op.again=0; op.tag++;
    op.end=u_now()+u_hz()*secs;
}
static void unhalt(struct host *h,int in){ xhc_ep_fix(in?h->in:h->out); xhc_ctl(dv[h->dev].c,dv[h->dev].slot,2,1,0,in?h->ain:h->aout,0,0,500u); }
static void bot_reset(struct host *h)                         /* Bulk-Only "reset recovery" */
{
    const struct dev *d=&dv[h->dev];
    xhc_ep_fix(h->out); xhc_ep_fix(h->in); ctl(d,0x21,0xff,0,h->ifn,0,0); u_ms(50); unhalt(h,1); unhalt(h,0);
}
static void op_end(int r){ op.res=r; op.st=9; last_io=u_now(); }
/* 0 running, 1 good, 2 check condition, -1 transport failed */
static int op_poll(void)
{
    struct host *h=&ho[op.host]; unsigned g=0; int cc;
    if(op.st==9)return op.res;
    if(!h->used){ op_end(-1); return -1; }
    if(u_now()>op.end){ bot_reset(h); op_end(-1); return -1; }
    switch(op.st){
    case 0: {
        memset(sbuf,0,31); sbuf[0]='U'; sbuf[1]='S'; sbuf[2]='B'; sbuf[3]='C'; memcpy(sbuf+4,&op.tag,4); memcpy(sbuf+8,&op.len,4);
        sbuf[12]=op.in&&op.len?0x80u:0u; sbuf[13]=op.lun; sbuf[14]=(uint8_t)op.cl; memcpy(sbuf+15,op.cb,16);
        if(xhc_xfer(h->out,sbuf,31u)){ op_end(-1); break; }
        op.st=1; break; }
    case 1: if(!(cc=xhc_result(h->out,&g)))break;
        if(cc!=1){ bot_reset(h); op_end(-1); break; }
        if(op.len){ xhc_xfer(op.in?h->in:h->out,op.p,op.len); op.st=2; } else { xhc_xfer(h->in,sbuf+32,13u); op.st=3; }
        break;
    case 2: if(!(cc=xhc_result(op.in?h->in:h->out,&g)))break;
        op.got=g; if(cc==6)unhalt(h,op.in); else if(cc!=1&&cc!=13){ bot_reset(h); op_end(-1); break; }
        xhc_xfer(h->in,sbuf+32,13u); op.st=3; break;
    case 3: if(!(cc=xhc_result(h->in,&g)))break;
        if(cc==6&&!op.again){ op.again=1; unhalt(h,1); xhc_xfer(h->in,sbuf+32,13u); break; }
        { uint32_t t; memcpy(&t,sbuf+36,4);
          if((cc!=1&&cc!=13)||g!=13u||b32(sbuf+32)!=0x55534253u||t!=op.tag||sbuf[44]>1u){ bot_reset(h); op_end(-1); break; } }
        op_end(sbuf[44]?2:1); break;
    }
    return op.st==9?op.res:0;
}
static void f32(unsigned w,uint32_t v){ u_frum[w]=__builtin_bswap32(v); }
static uint32_t g32(unsigned w){ return __builtin_bswap32(u_frum[w]); }
static int frum(void){ return u_frum&&g32(0)==FRF_UM_MAGIC&&g32(1)==FRF_UM_VERSION; }
static void units_publish(void)
{
    static uint64_t due; if(!frum()||(!umod&&u_now()<due))return;
    due=u_now()+ms_t(200); umod=0;
    unsigned n=0,rw=0; const unsigned E=FRF_UM_EXT_OFFSET/4u;
    for(unsigned i=0;i<FRF_UM_MAX_UNITS;i++){
        const struct unit *u=&un[i]; const unsigned o=E+4u+8u*i; const uint32_t cap=u->used?u->cap:0u; if(u->used)n=i+1u;
        if(cap&&!u->wp)rw=1;
        f32(o,cap?1u:0u); f32(o+1u,cap); f32(o+2u,512u); f32(o+3u,u->change); f32(o+4u,cap?(u->wp?0u:FRF_UM_UNIT_WRITE)|(u->rdb?FRF_UM_UNIT_RDB:0u):0u);
        f32(o+5u,u->used?dv[ho[u->host].dev].slot:0u); f32(o+6u,u->used?u->lun:0u); f32(o+7u,u->errs);
    }
    f32(E+1u,FRF_UM_EXT_VERSION); f32(E+2u,n); f32(E,FRF_UM_EXT_MAGIC);
    f32(14,un[0].used?1u:0u); f32(15,rw?0x50493457u:0x50493452u);       /* PI4W / PI4R, what usbmass.device looks for */
    f32(5,un[0].used?un[0].cap:0u); f32(7,un[0].change); f32(4,un[0].used&&un[0].cap?1u:0u);
}
static void media(struct unit *u,uint32_t cap){ if(u->cap==cap)return; u->cap=cap; u->change++; umod=1; text(); }
static void fr_done(int ok)
{
    f32(12,ok?fr_n*512u:0xffffffffu); f32(13,fr_seq); f32(FRF_UM_EXT_OFFSET/4u+3u,0); __asm__ volatile("dsb sy":::"memory");
    f32(3,ok?FRF_UM_DONE:FRF_UM_ERROR); fr_on=0;
}
static void rw10(uint8_t *c,uint8_t o,uint32_t l,uint32_t n){ memset(c,0,10); c[0]=o; c[2]=(uint8_t)(l>>24); c[3]=(uint8_t)(l>>16); c[4]=(uint8_t)(l>>8); c[5]=(uint8_t)l; c[7]=(uint8_t)(n>>8); c[8]=(uint8_t)n; }
enum { U_INQ,U_TUR,U_SENSE,U_CAP,U_WP,U_RDB,U_WATCH,U_WSENSE,U_START };
static void unit_op(unsigned i)                               /* begin the next command of the unit's start-up or watch cycle */
{
    struct unit *u=&un[i]; uint8_t c[10]; memset(c,0,10); uwho=(uint8_t)i;
    switch(u->step){
    case U_INQ: c[0]=0x12; c[4]=36; op_go(u->host,u->lun,c,6,dbuf,36,1,5); break;
    case U_TUR: case U_WATCH: op_go(u->host,u->lun,c,6,0,0,0,10); break;
    case U_SENSE: case U_WSENSE: c[0]=3; c[4]=18; op_go(u->host,u->lun,c,6,dbuf,18,1,5); break;
    case U_START: c[0]=0x1b; c[4]=1; op_go(u->host,u->lun,c,6,0,0,0,20); break;
    case U_CAP: c[0]=0x25; op_go(u->host,u->lun,c,10,dbuf,8,1,10); break;
    case U_WP: c[0]=0x1a; c[2]=0x3f; c[4]=192; op_go(u->host,u->lun,c,6,dbuf,192,1,5); break;
    case U_RDB: rw10(c,0x28,0,16); op_go(u->host,u->lun,c,10,dbuf,8192,1,10); break;
    default: break;
    }
}
static void unit_result(struct unit *u,int r)
{
    const uint64_t t=u_now(); u->next=t;
    if(r<0){ if(++u->errs>5u){ u->bad=1; media(u,0); } u->next=t+ms_t(500); u->step=u->cap?U_WATCH:U_TUR; return; }
    switch(u->step){
    case U_INQ: u->rmb=r==1&&(dbuf[1]&0x80u); if(r==1&&(dbuf[0]&31u)!=0&&(dbuf[0]&31u)!=14u&&(dbuf[0]&31u)!=7u)u->bad=1; u->step=U_TUR; break;
    case U_TUR: u->step=r==1?U_CAP:U_SENSE; break;
    case U_SENSE:
        if(r==1&&(dbuf[2]&15u)==2u&&dbuf[12]==4u&&dbuf[13]==2u)u->step=U_START;
        else{ u->step=U_TUR; if(u->tries<250u)u->tries++; u->next=t+ms_t(u->tries<20u?250u:2000u); }
        break;
    case U_START: u->step=U_TUR; u->next=t+ms_t(250); break;
    case U_CAP: {
        if(r!=1){ u->step=U_SENSE; break; }
        const uint32_t last=b32(dbuf),bs=b32(dbuf+4); if(bs!=512u||!last){ u->bad=1; break; }
        u->ncap=last==0xffffffffu?last:last+1u; u->tries=u->errs=u->rdb=u->wp=0; u->step=U_WP;
        break; }
    case U_WP: if(r==1&&op.got>=4u)u->wp=dbuf[2]>>7; u->step=U_RDB; break;
    case U_RDB: if(r==1)for(unsigned b=0;b<16u;b++)if(b32(dbuf+512u*b)==0x5244534bu)u->rdb=1;
        u->step=U_WATCH; u->next=t+ms_t(1000); media(u,u->ncap); break;
    case U_WATCH: u->next=t+ms_t(1000); if(r!=1){ u->step=U_WSENSE; u->next=t; } break;
    case U_WSENSE: { const unsigned k=r==1?dbuf[2]&15u:0u; if(k==2u||k==6u){ media(u,0); u->tries=0; u->step=U_TUR; } else { u->step=U_WATCH; u->next=t+ms_t(1000); } break; }
    default: break;
    }
}

static void disk_poll(void)
{
    const uint64_t t=u_now(); units_publish();
    if(op.on){
        const int r=op_poll(); if(!r)return;
        op.on=0;
        if(fr_on==2){                                          /* the Amiga's request */
            struct unit *u=&un[fr_u];
            if(r==1&&op.got==op.len){ if(fr_wr){ sync_unit=(uint8_t)fr_u; sync_at=t+ms_t(700); } u->errs=0; fr_done(1); }
            else if(!fr_wr&&fr_try++<2u)fr_on=1;                /* reads may be repeated, writes never */
            else{ fr_done(0); u->step=U_WATCH; u->next=t; }
        }else if(uwho<FRF_UM_MAX_UNITS&&un[uwho].used)unit_result(&un[uwho],r);
        return;
    }
    if(!fr_on&&frum()&&g32(3)==FRF_UM_REQ){
        const uint32_t cmd=g32(9); fr_seq=g32(8); fr_lba=g32(10); fr_n=g32(11); fr_u=g32(FRF_UM_EXT_OFFSET/4u+3u); fr_wr=cmd==FRF_UM_WRITE; fr_try=0;
        f32(3,FRF_UM_BUSY);
        const struct unit *u=fr_u<FRF_UM_MAX_UNITS?&un[fr_u]:0;
        if(!u||!u->used||!u->cap||(cmd!=FRF_UM_READ&&cmd!=FRF_UM_WRITE)||!fr_n||fr_n>FRF_UM_MAX_SECTORS||fr_lba>=u->cap||fr_n>u->cap-fr_lba||(fr_wr&&u->wp))fr_done(0);
        else fr_on=1;
    }
    if(fr_on==1){
        uint8_t c[10]; rw10(c,fr_wr?0x2a:0x28,fr_lba,fr_n); fr_on=2;
        op_go(un[fr_u].host,un[fr_u].lun,c,10,(uint8_t*)(uintptr_t)(u_frum+16),fr_n*512u,!fr_wr,fr_wr?30u:15u); return;
    }
    if(sync_unit!=NONE&&t>=sync_at){                           /* written data must reach the medium, not only the drive's cache */
        const unsigned i=sync_unit; uint8_t c[10]; memset(c,0,10); c[0]=0x35; sync_unit=NONE; uwho=NONE;
        if(un[i].used&&un[i].cap){ op_go(un[i].host,un[i].lun,c,10,0,0,0,30); return; }
    }
    for(unsigned k=0;k<FRF_UM_MAX_UNITS;k++){
        static unsigned rr; const unsigned i=rr++%FRF_UM_MAX_UNITS; struct unit *u=&un[i];
        if(!u->used||u->bad||t<u->next||(u->cap&&(!u->rmb||t-last_io<ms_t(1000))))continue;
        unit_op(i); return;
    }
}

/* ---- devices coming and going ---- */
static void drop(unsigned i)
{
    struct dev *d=&dv[i]; if(!d->used)return;
    for(unsigned p=0;p<MAXPORT;p++)if(d->hub&&d->child[p]!=NONE)drop(d->child[p]);
    int keys=0;
    for(unsigned k=0;k<MAXIF;k++)if(hi[k].used&&hi[k].dev==i){ if(hi[k].kind==K_KBD)keys=1; if(hi[k].kind==K_PAD)h6_pad_clear(i); hi[k].used=0; }
    if(keys)keys_merge();
    mouse_buttons(); mouse_flush();
    for(unsigned k=0;k<4u;k++){
        if(md[k].used&&md[k].dev==i)md[k].used=0;
        if(ho[k].used&&ho[k].dev==i){
            for(unsigned u=0;u<FRF_UM_MAX_UNITS;u++)if(un[u].used&&un[u].host==k){ if(un[u].cap)un[u].change++; un[u].used=0; un[u].cap=0; if(fr_on&&fr_u==u){ if(fr_on==2)op.on=0; fr_done(0); } if(sync_unit==u)sync_unit=NONE; }
            if(op.on&&op.host==k)op.on=0;
            ho[k].used=0; umod=1;
        }
    }
    if(d->parent!=NONE)dv[d->parent].child[d->pport]=NONE; else rdev[d->c][d->rport-1u]=NONE;
    if(!xhc_dead(d->c))xhc_slot_free(d->c,d->slot);
    d->used=0; u_st.devs[d->c]--; text();
}
static struct hid *hid_new(unsigned dev,unsigned kind,unsigned ifn,int in)
{
    for(unsigned k=0;k<MAXIF;k++)if(!hi[k].used){ struct hid *h=&hi[k]; memset(h,0,sizeof(*h)); h->dev=(uint8_t)dev; h->kind=(uint8_t)kind; h->ifn=(uint8_t)ifn; h->in=in; h->out=-1; h->pad=-1; return h; }
    return 0;
}
static void out_ep(struct hid *h){ if(h->out<0&&h->oaddr){ const struct dev *d=&dv[h->dev]; h->out=xhc_ep_open(d->c,d->slot,h->oaddr,3,h->omps,8,0); if(h->out<0)h->oaddr=0; } }
static int send_out(struct hid *h,const uint8_t *d,unsigned n)  /* starts one packet; 0 = started */
{
    out_ep(h); if(h->out<0||xhc_busy(h->out))return -1;
    unsigned g; const int cc=xhc_result(h->out,&g); if(cc>1&&cc!=13)xhc_ep_fix(h->out);
    memcpy(xhc_buf(h->out),d,n); return xhc_xfer(h->out,xhc_buf(h->out),n);
}
static void send_wait(struct hid *h,const uint8_t *d,unsigned n){ if(send_out(h,d,n))return; for(unsigned k=0;k<25u&&xhc_busy(h->out);k++)u_ms(2); if(xhc_busy(h->out))xhc_ep_fix(h->out); }
static void name(struct dev *d,const char *s){ unsigned n=0; while(d->what[n]&&n<11u)n++; if(n&&n<11u)d->what[n++]='+'; while(*s&&n<11u)d->what[n++]=*s++; d->what[n]=0; }

static int hub_setup(struct dev *d,const uint8_t *ep,unsigned proto)
{
    uint8_t h[16]; const int ss=d->speed>=SP_SS; memset(h,0,16);
    if(ss)ctl(d,0x20,12,d->depth,0,0,0);                      /* SET_HUB_DEPTH */
    const int r=ctl(d,0xa0,6,ss?0x2a00:0x2900,0,ss?12:9,h); if(r<7)return 0x50;
    unsigned n=h[2]; if(n>MAXPORT-1u)n=MAXPORT-1u;
    d->hub=1; d->nports=(uint8_t)n; for(unsigned p=0;p<MAXPORT;p++)d->child[p]=NONE;
    if(xhc_slot_hub(d->c,d->slot,n,d->speed==SP_HS?(h[3]>>5)&3u:0u))return 0x52;
    for(unsigned p=1;p<=n;p++)ctl(d,0x23,3,8,(uint16_t)p,0,0);   /* port power */
    u_ms(h[5]*2u+100u);
    d->hep=-1; if(ep)d->hep=xhc_ep_open(d->c,d->slot,ep[2],3,(ep[4]|(unsigned)ep[5]<<8)&0x7ffu,ep[6]>9u?9u:ep[6],0);
    d->pend=((1u<<n)-1u)<<1; d->poll=u_now()+ms_t(1500); (void)proto; name(d,ss?"HUB3":"HUB"); return 0;
}
/* the device answers at its address; read what it is and start it. 0 = fine, else an error code worth a retry */
static int enumerate(unsigned di)
{
    struct dev *d=&dv[di]; int r=-1; const unsigned c=d->c,s=d->slot; uint8_t *b=tb;
    for(unsigned k=0;k<3u&&r<8;k++){ r=ctl(d,0x80,6,0x100,0,8,b); if(r<8)u_ms(50); }
    if(r<8)return r<0&&r>-16?0x10-r:0x1f;
    const unsigned mps=b[7]; d->cls=b[4];
    if(d->speed<=SP_LS&&mps!=8u&&(mps==16u||mps==32u||mps==64u)&&xhc_mps0(c,s,mps))return 0x21;
    r=ctl(d,0x80,6,0x100,0,18,b); if(r<18)return 0x22;
    d->vid=(uint16_t)(b[8]|(unsigned)b[9]<<8); d->pid=(uint16_t)(b[10]|(unsigned)b[11]<<8);
    if(ctl(d,0x80,6,0x200,0,9,b)<9)return 0x30;
    unsigned tot=b[2]|(unsigned)b[3]<<8; if(tot>sizeof(cfg))tot=sizeof(cfg);
    r=ctl(d,0x80,6,0x200,0,(uint16_t)tot,cfg); if(r<9)return 0x31;
    if((unsigned)r<tot)tot=(unsigned)r;
    if(xhc_ctl(c,s,0,9,cfg[5],0,0,0,5000u)<0)return 0x40;
    u_ms(10);
    unsigned kind=0,ifn=0,ptype=0,rdlen=0,outep=0,omps=0,hubp=0; const uint8_t *hubep=0; struct hid *cur=0; struct midi *cm=0; struct host *ch=0; int found=0;
    enum { X_KBD=1,X_MOUSE,X_HUB,X_PAD,X_HID,X_MIDI,X_DISK };
    for(unsigned i=0;i+1u<tot&&cfg[i]>=2u;i+=cfg[i]){
        const uint8_t *q=cfg+i; if(i+q[0]>tot)break;
        if(q[1]==4&&q[0]>=9u){                                    /* interface */
            kind=0; ifn=q[2]; ptype=0; rdlen=0; outep=0; cur=0; cm=0; ch=0;
            if(q[3])continue;                                     /* alternate settings are not used */
            if(q[5]==3&&q[6]==1&&q[7]==1)kind=X_KBD;
            else if(q[5]==3&&q[6]==1&&q[7]==2)kind=X_MOUSE;
            else if(q[5]==9){ kind=X_HUB; hubp=q[7]; }
            else if(q[5]==3)kind=X_HID;
            else if(q[5]==1&&q[6]==3)kind=X_MIDI;
            else if(q[5]==8&&(q[6]==6||q[6]==5||q[6]==2)&&q[7]==0x50)kind=X_DISK;
            else if((ptype=(unsigned)h6_pad_vendor_kind(d->vid,ifn,q[5],q[6],q[7]))!=0)kind=X_PAD;
            continue;
        }
        if(q[1]==0x21&&q[0]>=9u){ rdlen=q[7]|(unsigned)q[8]<<8; continue; }
        if(q[1]!=5||q[0]<7u||!kind)continue;
        const unsigned m=(q[4]|(unsigned)q[5]<<8)&0x1fffu,type=q[3]&3u,in=q[2]>>7;
        const unsigned burst=d->speed>=SP_SS&&i+q[0]+6u<=tot&&q[q[0]+1u]==0x30u?q[q[0]+2u]:0u;
        if(kind==X_HUB){ if(in&&type==3u&&!hubep)hubep=q; continue; }
        if(kind==X_MIDI){
            if(type<2u)continue;
            if(!cm){ for(unsigned k=0;k<4u;k++)if(!md[k].used){ cm=&md[k]; memset(cm,0,sizeof(*cm)); cm->dev=(uint8_t)di; cm->in=cm->out=-1; break; } if(!cm)continue; }
            const int e=xhc_ep_open(c,s,q[2],type,m,q[6],burst); if(e<0)continue;
            if(in&&cm->in<0)cm->in=e; else if(!in&&cm->out<0)cm->out=e;
            if(!cm->used){ cm->used=1; found=1; name(d,"MIDI"); }
            continue;
        }
        if(kind==X_DISK){
            if(type!=2u)continue;
            if(!ch){ for(unsigned k=0;k<4u;k++)if(!ho[k].used){ ch=&ho[k]; memset(ch,0,sizeof(*ch)); ch->dev=(uint8_t)di; ch->ifn=(uint8_t)ifn; ch->in=ch->out=-1; break; } if(!ch)continue; }
            const int e=xhc_ep_open(c,s,q[2],2,m,0,burst); if(e<0)continue;
            if(in&&ch->in<0){ ch->in=e; ch->ain=q[2]; } else if(!in&&ch->out<0){ ch->out=e; ch->aout=q[2]; }
            if(ch->in>=0&&ch->out>=0&&!ch->used){
                b[0]=0; r=ctl(d,0xa1,0xfe,0,(uint16_t)ifn,1,b); unsigned nl=r==1&&b[0]<8u?b[0]+1u:1u; ch->used=1; found=1; name(d,"DISK");
                for(unsigned l=0,u=0;l<nl&&u<FRF_UM_MAX_UNITS;u++)if(!un[u].used){ const uint32_t cg=un[u].change; memset(&un[u],0,sizeof(un[u])); un[u].change=cg; un[u].used=1; un[u].host=(uint8_t)(ch-ho); un[u].lun=(uint8_t)l++; }
                umod=1;
            }
            continue;
        }
        if(type!=3u)continue;
        if(!in){ outep=q[2]&15u; omps=m&0x7ffu; if(omps>64u)omps=64u; if(cur){ cur->oaddr=(uint8_t)outep; cur->omps=(uint8_t)omps; } continue; }
        if(cur||(kind!=X_KBD&&kind!=X_MOUSE&&kind!=X_HID&&kind!=X_PAD))continue;   /* first IN endpoint of the interface */
        int n=0,slot=-1; const unsigned ival=d->speed>=SP_HS&&q[6]>7u?7u:q[6];
        if(kind!=X_PAD&&rdlen){ if(rdlen>sizeof(rdsc))rdlen=sizeof(rdsc); n=ctl(d,0x81,6,0x2200,(uint16_t)ifn,(uint16_t)rdlen,rdsc); if(n<0)n=0; }
        if(kind==X_KBD){
            ctl(d,0x21,11,0,(uint16_t)ifn,0,0); ctl(d,0x21,10,0,(uint16_t)ifn,0,0);   /* boot protocol, report on change only */
            const int e=xhc_ep_open(c,s,q[2],3,m,ival,burst); if(e<0||!(cur=hid_new(di,K_KBD,ifn,e)))continue;
            cur->rid=p111_pi4_find_keyboard_report_id(rdsc,(unsigned)n); cur->used=1; found=1; name(d,"KBD"); continue;
        }
        if(kind!=X_PAD){ ptype=(unsigned)h6_pad_hid_kind(d->vid,d->pid); if(!ptype)ptype=PAD_HID; }
        static hm_desc map; const int mouse=kind!=X_PAD&&hm_parse(&map,rdsc,(unsigned)n);
        slot=h6_pad_add(di,di,ifn,(int)ptype,rdsc,(unsigned)n);
        if(slot>=0){
            const int e=xhc_ep_open(c,s,q[2],3,m,ival,burst); if(e<0||!(cur=hid_new(di,K_PAD,ifn,e)))continue;
            if(kind==X_MOUSE)ctl(d,0x21,11,1,(uint16_t)ifn,0,0);       /* pad and mouse share it: full reports */
            if(kind!=X_PAD)ctl(d,0x21,10,0,(uint16_t)ifn,0,0);
            else if(ptype==PAD_X360)ctl(d,0xc1,1,0x100,(uint16_t)ifn,20,b);  /* clones wait for this */
            cur->pad=(int8_t)slot; cur->ptype=(uint8_t)ptype; cur->oaddr=(uint8_t)outep; cur->omps=(uint8_t)omps; cur->map=map; cur->used=1; found=1; name(d,"PAD"); continue;
        }
        if(kind==X_MOUSE||mouse){                                 /* the report protocol carries the wheel, the boot protocol does not have to */
            const int boot=!mouse; if(kind==X_MOUSE)ctl(d,0x21,11,boot?0:1,(uint16_t)ifn,0,0);
            ctl(d,0x21,10,0,(uint16_t)ifn,0,0);
            const int e=xhc_ep_open(c,s,q[2],3,m,ival,burst); if(e<0||!(cur=hid_new(di,K_MOUSE,ifn,e)))continue;
            cur->boot=(uint8_t)boot; cur->map=map; cur->used=1; found=1; name(d,"MOUSE");
        }
    }
    if(hubep||d->cls==9u)return hub_setup(d,hubep,hubp);
    for(unsigned i=0;i<MAXIF;i++){                                /* pads that start on request, as on the H6 */
        static const uint8_t power[5]={5,0x20,0,1,0},ones[5]={5,0x20,1,0x0f,6},led[7]={0x0a,0x20,2,3,0,1,0x14},auth[6]={6,0x20,3,2,1,0},l360[3]={1,3,2};
        struct hid *p=&hi[i]; if(!p->used||p->dev!=di||p->kind!=K_PAD)continue;
        if(p->ptype==PAD_X360)send_wait(p,l360,3);
        if(p->ptype!=PAD_GIP)continue;
        send_wait(p,power,5); if(d->vid==0x045eu&&d->pid==0x02eau)send_wait(p,ones,5);
        send_wait(p,led,7); send_wait(p,auth,6);
    }
    if(!found)name(d,"OTHER");
    return 0;
}
/* a port has a freshly reset, enabled device: address it and start it. Every second try reads the first bytes before
 * the address is set, the way old Windows did, for devices that only know that order. */
static int arrive(unsigned c,unsigned parent,unsigned pport,unsigned speed,unsigned tries,unsigned *made)
{
    unsigned i=0; while(i<MAXDEV&&dv[i].used)i++;
    if(i==MAXDEV)return 0x61;
    struct dev *d=&dv[i]; xslot_t q; memset(d,0,sizeof(*d)); memset(&q,0,sizeof(q)); d->hep=-1;
    d->c=(uint8_t)c; d->parent=(uint8_t)parent; d->pport=(uint8_t)pport; d->speed=(uint8_t)speed;
    if(parent==NONE)d->rport=(uint8_t)(pport+1u);
    else{
        const struct dev *h=&dv[parent]; d->rport=h->rport; d->depth=(uint8_t)(h->depth+1u); if(d->depth>5u)return 0x60;
        d->route=h->route|((pport>15u?15u:pport)<<(4u*h->depth));
        if(speed==SP_FS||speed==SP_LS){ if(h->speed==SP_HS){ d->tts=h->slot; d->ttp=(uint8_t)pport; } else { d->tts=h->tts; d->ttp=h->ttp; } }
    }
    q.route=d->route; q.speed=d->speed; q.rport=d->rport; q.tts=d->tts; q.ttp=d->ttp;
    const int old=(tries&1u)&&speed<=SP_HS;
    int s=xhc_slot_new(c,&q,old); if(s<0)return 0x20-s>0x2f?0x2f:0x20-s;
    d->slot=(uint8_t)s;
    if(old){ const int r=xhc_ctl(c,(unsigned)s,0x80,6,0x100,0,8,tb,500); xhc_slot_free(c,(unsigned)s); (void)r; return -1; }
    d->used=1; if(parent==NONE)rdev[c][pport]=(uint8_t)i; else dv[parent].child[pport]=(uint8_t)i;
    u_st.devs[c]++; *made=i;
    const int e=enumerate(i); if(e)drop(i);
    text(); return e;
}
static void root_port(unsigned c,unsigned p)
{
    uint32_t v=xhc_portsc(c,p); const uint64_t t=u_now();
    if(v==0xffffffffu)return;
    u_st.portsc[c]=v;
    if(v&(0x7fu<<17)){
        xhc_port_ack(c,p,v); if(v&(1u<<17)){ u_st.port_events[c]++; rfail[c][p]=0; ragain[c][p]=t; if(rdev[c][p]!=NONE)drop(rdev[c][p]); }
        v=xhc_portsc(c,p);
    }
    if(!(v&1u)){
        if(rdev[c][p]!=NONE)drop(rdev[c][p]);
        const unsigned l=(v>>5)&15u; if(xhc_is_usb3(c,p)&&(l==6u||l==10u)&&t>=ragain[c][p]){ xhc_port_reset(c,p,1); ragain[c][p]=u_now()+ms_t(2000); }  /* stuck USB 3 link */
        return;
    }
    if(rdev[c][p]!=NONE){ if(!(v&2u)){ drop(rdev[c][p]); ragain[c][p]=t+ms_t(100); } return; }
    if(rfail[c][p]>=8u||t<ragain[c][p])return;
    u_ms(100); if(!(xhc_portsc(c,p)&1u))return;                    /* contacts settle */
    unsigned made=0; int e=-1,sp;
    for(unsigned k=0;k<2u&&e==-1;k++){
        v=xhc_portsc(c,p); sp=xhc_is_usb3(c,p)&&(v&2u)&&!rfail[c][p]?(int)((v>>10)&15u):xhc_port_reset(c,p,xhc_is_usb3(c,p)&&(rfail[c][p]&1u));
        if(sp<=0){ e=0x11; break; }
        e=arrive(c,NONE,p,(unsigned)sp,k?0u:rfail[c][p],&made);
    }
    if(e){ rfail[c][p]++; u_st.err[c]=(uint32_t)e; ragain[c][p]=u_now()+ms_t(300u*rfail[c][p]); text(); }
}
static void hub_port(unsigned i,unsigned p)
{
    struct dev *h=&dv[i]; const int ss=h->speed>=SP_SS; uint8_t b[4]; const uint64_t t=u_now();
#define CLR(f) ctl(h,0x23,1,(f),(uint16_t)p,0,0)
    if(h->fail[p]&&h->child[p]==NONE&&t<h->again[p]){ h->pend|=1u<<p; return; }
    if(ctl(h,0xa3,0,0,(uint16_t)p,4,b)<4)return;
    unsigned st=b[0]|(unsigned)b[1]<<8,ch=b[2]|(unsigned)b[3]<<8;
    if(ch&1u){ CLR(16); h->fail[p]=0; h->again[p]=t; u_st.port_events[h->c]++; if(h->child[p]!=NONE)drop(h->child[p]); }
    if(ch&2u)CLR(17);
    if(ch&4u)CLR(18);
    if(ch&8u){ CLR(19); if(!(st&(ss?0x200u:0x100u)))ctl(h,0x23,3,8,(uint16_t)p,0,0); }     /* over-current is over: power back on */
    if(ch&16u)CLR(20);
    if(ss){ if(ch&32u)CLR(29); if(ch&64u)CLR(25); if(ch&128u)CLR(26); }
    if(!(st&1u)){ if(h->child[p]!=NONE)drop(h->child[p]); return; }
    if(h->child[p]!=NONE){ if(!(st&2u)){ drop(h->child[p]); h->pend|=1u<<p; } return; }
    if(h->fail[p]>=6u)return;
    if(t<h->again[p]){ h->pend|=1u<<p; return; }
    u_ms(100); if(ctl(h,0xa3,0,0,(uint16_t)p,4,b)<4||!(b[0]&1u))return;
    unsigned made=0; int e=-1;
    for(unsigned k=0;k<2u&&e==-1;k++){
        ctl(h,0x23,3,ss&&(h->fail[p]&1u)?28:4,(uint16_t)p,0,0); unsigned n=0;
        do{ u_ms(10); if(ctl(h,0xa3,0,0,(uint16_t)p,4,b)<4)return; }while(++n<60u&&((b[0]&0x10u)||!(b[2]&(ss?0x30u:0x10u))));
        CLR(20); if(ss){ CLR(29); CLR(25); }
        u_ms(20); if(!(b[0]&2u)){ e=0x12; break; }
        e=arrive(h->c,i,p,ss?SP_SS:b[1]&2u?SP_LS:b[1]&4u?SP_HS:SP_FS,k?0u:h->fail[p],&made);
        if(!h->used)return;
    }
    if(e){ h->fail[p]++; h->again[p]=u_now()+ms_t(300u*h->fail[p]); if(h->fail[p]<6u)h->pend|=1u<<p; u_st.err[h->c]=(uint32_t)e; text(); }
}
static void hubs(void)
{
    for(unsigned i=0;i<MAXDEV;i++){
        struct dev *h=&dv[i]; if(!h->used||!h->hub)continue;
        uint8_t r[4]={0}; const int n=xhc_in(h->hep,r,4u); if(n>0)h->pend|=r[0]|(unsigned)r[1]<<8;
        if(xhc_failed(h->hep))xhc_in_fix(h->hep);
        if(u_now()>=h->poll){ h->pend|=((1u<<h->nports)-1u)<<1; h->poll=u_now()+ms_t(3000); }  /* hubs that never say a word */
        const uint32_t w=h->pend; h->pend=0;
        for(unsigned p=1;p<=h->nports;p++)if((w>>p)&1u){ hub_port(i,p); if(!h->used)break; }
    }
}
static void hid_service(void)
{
    for(unsigned i=0;i<MAXIF;i++){
        struct hid *p=&hi[i]; if(!p->used)continue; const uint64_t t=u_now();
        if(xhc_failed(p->in)&&t>=p->retry){ xhc_in_fix(p->in); p->retry=u_now()+ms_t(50); }
        if(p->kind!=K_PAD||!p->oaddr)continue;
        if(p->ptype==PAD_SWITCH&&p->step<5u&&t>=p->ask){          /* Pi 4 R96 start sequence, one packet at a time so the replies are read */
            static const uint8_t c[5][12]={{0x80,2},{0x80,3},{0x80,2},{0x80,4},{1,0,0,1,0x40,0x40,0,1,0x40,0x40,3,0x30}};
            uint8_t o[64]; memset(o,0,64); memcpy(o,c[p->step],12); if(!send_out(p,o,64))p->step++;
            p->ask=u_now()+ms_t(83);
        }
        if(p->ptype!=PAD_X360W)continue;                          /* wireless receiver: light, and "who is there" */
        if(p->led){ const uint8_t l[12]={0,0,8,(uint8_t)(0x46u+(unsigned)p->pad%4u)}; if(!send_out(p,l,12))p->led=0; }
        else if(t>=p->ask){ static const uint8_t q[12]={8,0,0x0f,0xc0}; send_out(p,q,12); p->ask=u_now()+ms_t(2000); }
    }
    for(unsigned i=0;i<4u;i++){
        struct midi *m=&md[i]; if(!m->used||u_now()<m->retry)continue;
        if(m->in>=0&&xhc_failed(m->in)){ xhc_in_fix(m->in); m->retry=u_now()+ms_t(50); }
        unsigned g; if(m->out>=0&&!xhc_busy(m->out)){ const int cc=xhc_result(m->out,&g); if(cc>1&&cc!=13){ xhc_ep_fix(m->out); m->retry=u_now()+ms_t(50); } }
    }
}
static unsigned puts_(char *o,unsigned l,const char *s){ while(*s&&l<63u)o[l++]=*s++; return l; }
static unsigned hx(char *o,unsigned l,uint32_t v,unsigned d){ while(d--&&l<63u)o[l++]="0123456789ABCDEF"[(v>>(4u*d))&15u]; return l; }
static void text(void)                                          /* "U0.1.3 046D:C077 MOUSE  LS" */
{
    static const char *const sp[]={"","FS","LS","HS","SS","SS"}; unsigned n=0; uint8_t cm=0,ck=0,cp=0,cd=0,ci=0;
    for(unsigned i=0;i<MAXIF;i++)if(hi[i].used){ if(hi[i].kind==K_KBD)ck++; else if(hi[i].kind==K_MOUSE)cm++; else cp++; }
    for(unsigned i=0;i<4u;i++){ if(md[i].used)ci++; if(ho[i].used)cd++; }
    u_st.nmouse=cm; u_st.nkbd=ck; u_st.npad=cp; u_st.nmidi=ci; u_st.ndisk=cd; if(u_midi)u_midi[0x14]=ci; u_st.pad_id=0;
    for(unsigned i=0;i<MAXDEV;i++){
        const struct dev *d=&dv[i]; if(!d->used)continue;
        for(unsigned k=0;k<MAXIF;k++)if(hi[k].used&&hi[k].dev==i&&hi[k].kind==K_PAD&&!u_st.pad_id)u_st.pad_id=(uint32_t)d->vid<<16|d->pid;
        if(n==8u)continue;
        char *o=u_text[n++]; unsigned l=puts_(o,0,"U"); o[l++]=(char)('0'+d->c); o[l++]='.'; o[l++]=(char)('0'+d->rport);
        for(unsigned k=0;k<d->depth&&l<20u;k++){ o[l++]='.'; o[l++]="0123456789ABCDEF"[(d->route>>(4u*k))&15u]; }
        while(l<13u)o[l++]=' ';
        l=hx(o,l,d->vid,4); o[l++]=':'; l=hx(o,l,d->pid,4); o[l++]=' '; o[l++]=sp[d->speed<6u?d->speed:0][0]; o[l++]=sp[d->speed<6u?d->speed:0][1]; o[l++]=' '; l=puts_(o,l,d->what[0]?d->what:"...");
        for(unsigned k=0;k<FRF_UM_MAX_UNITS;k++)if(un[k].used&&dv[ho[un[k].host].dev].slot==d->slot&&ho[un[k].host].dev==i){
            l=puts_(o,l," UNIT"); if(l<62u)o[l++]=(char)('0'+k); if(un[k].cap){ uint32_t mb=un[k].cap/2048u; char t[8]; unsigned q=0; do{ t[q++]=(char)('0'+mb%10u); mb/=10u; }while(mb); if(l<62u)o[l++]=' '; while(q&&l<62u)o[l++]=t[--q]; l=puts_(o,l,"MB"); if(un[k].rdb)l=puts_(o,l," RDB"); if(un[k].wp)l=puts_(o,l," RO"); } else l=puts_(o,l,un[k].bad?" ERROR":" WAIT"); }
        while(l<63u)o[l++]=' ';
        o[63]=0;
    }
    for(unsigned c=0;c<XC&&n<8u;c++)if(u_st.err[c]){ char *o=u_text[n++]; unsigned l=puts_(o,0,"U"); o[l++]=(char)('0'+c); l=puts_(o,l," LAST ERROR "); l=hx(o,l,u_st.err[c],2); while(l<63u)o[l++]=' '; o[63]=0; }
    for(;n<8u;n++){ for(unsigned l=0;l<63u;l++)u_text[n][l]=' '; u_text[n][63]=0; }
}
static void start(unsigned c)
{
    for(unsigned p=0;p<8u;p++){ rdev[c][p]=NONE; rfail[c][p]=0; ragain[c][p]=0; }
    const int r=xhc_start(c,xbase[c]); if(r){ u_st.err[c]=(uint32_t)-r; xhave[c]=2; text(); }
}
void u_core_start(const uintptr_t base[2],const uint8_t present[2])
{
    for(unsigned c=0;c<XC;c++){ xbase[c]=base[c]; xhave[c]=present[c]?1u:0u; for(unsigned p=0;p<8u;p++)rdev[c][p]=NONE; }
    text(); for(unsigned c=0;c<XC;c++)if(xhave[c]==1u)start(c);
}
void u_core_poll(void)
{
    static uint64_t dead_at[XC];
    u_pump();
    if(u_now()>=rpoll){
        rpoll=u_now()+ms_t(10);
        for(unsigned c=0;c<XC;c++){
            if(xhave[c]!=1u)continue;
            if(xhc_dead(c)){                                     /* controller stopped: start it again, everything on it re-appears */
                if(u_now()<dead_at[c])continue;
                for(unsigned p=0;p<8u;p++)if(rdev[c][p]!=NONE)drop(rdev[c][p]);
                start(c); dead_at[c]=u_now()+ms_t(3000); continue;
            }
            for(unsigned p=0;p<xhc_ports(c);p++)root_port(c,p);
        }
    }
    hubs(); hid_service(); disk_poll();
}
