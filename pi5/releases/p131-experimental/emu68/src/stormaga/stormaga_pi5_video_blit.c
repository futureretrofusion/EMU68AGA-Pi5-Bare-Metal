/* SPDX-License-Identifier: GPL-2.0-only
 * P130 Pi5 AGA picture. The Pi 3/4 builds let the display hardware scale the 800 x 286 AGA frame (AGA-STORM
 * arm/aga_hvs.c). Here CPU3 does the same work into the firmware's own framebuffer, at the resolution the screen
 * really has. The rules are aga_hvs.c's: crop rectangles, fit(), Sharp / Smooth / TV, softness, scanline shapes,
 * CRT mask and the $DFF1F2 control words. Up to P129 the picture went into VideoCore5.card's fixed 720 x 576
 * RGB565 surface and the display stretched that again: sizes, whole-number scaling and scanlines never came out.
 */
#include <stdint.h>
#include <stddef.h>
#include "stormaga_pi5_video_blit.h"
#include "aga_crop.h"
#define AGA_W 800u
#define AGA_H 286u
#define MAX_W 4096u
#define MAX_H 2160u
#define LD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define ST(v,n) __atomic_store_n(&(v),(n),__ATOMIC_RELEASE)

/* ---- settings: agaboot's $DFF1F2 words (CPU0) and the on-screen menu (CPU2) write them, CPU3 reads ---- */
static int s_zoom,s_look,s_scale,s_scan,s_nscan=-1,s_top,s_shape,s_soft_h,s_soft_v,s_mask,s_bright,s_bx,s_by,s_px,s_py;
static int s_cut[2][4]={CROP_DEFAULT_PAL,CROP_DEFAULT_NTSC}; static uint32_t cut_latch; static int scan_select;
volatile uint32_t p93_agaboot_commands,p93_agaboot_last;
static int e3(uint32_t v){ return (int)((v&1u)|((v>>1)&6u)); }
static int lim(int v,int hi){ return v<0?0:v>hi?hi:v; }
int stormaga_pi5_agaboot_write(uint16_t word){
    const uint32_t v=word;
    if((v&0xFFF0u)==0x5900u){ const int z=(int)(v&7u); ST(s_zoom,z>4?0:z); ST(s_look,(v&8u)?0:1); }
    else if((v&0xFFFCu)==0x5920u)ST(s_look,(v&3u)>2u?1:(int)(v&3u));
    else if((v&0xFFF8u)==0x5970u)ST(s_scale,(int)(v&7u));
    else if((v&0xFFF2u)==0x5130u)ST(s_scale,e3(v));
    else if((v&0xFFF8u)==0x5980u)ST(s_scan,(v&7u)<=4u?(int)(v&7u)*25:0);
    else if((v&0xFFF2u)==0x5170u){ const int n=e3(v); ST(s_nscan,n>=1&&n<=5?(n-1)*25:-1); }
    else if((v&0xFFF2u)==0x5110u){ const int n=e3(v); ST(s_shape,n<=4&&n!=3?n:0); }
    else if((v&0xFFF2u)==0x5100u){ const int n=e3(v); ST(s_mask,n<=4?n:0); }
    else if((v&0xFF02u)==0x5000u)scan_select=(int)((v&1u)|((v>>1)&0x7Eu));
    else if((v&0xFF02u)==0x5300u){
        const int n=(int)((v&1u)|((v>>1)&0x7Eu)),pct=lim(n,100);
        if(scan_select==0)ST(s_scan,pct); else if(scan_select==2)ST(s_nscan,n>100?-1:pct); else if(scan_select==3)ST(s_top,n==1);
    }
    else if((v&0xFFC0u)==0x5D80u){ const int n=lim(10*(int)((v>>2)&15u),100); if(v&1u)ST(s_soft_v,n); else ST(s_soft_h,n); }
    else if((v&0xFFC2u)==0x58C0u)cut_latch=((cut_latch<<5)|((v&1u)|((v>>1)&0x1Eu)))&0x3FFu;
    else if((v&0xFFF2u)==0x5870u){ const int s=e3(v); ST(s_cut[(s>>2)&1][s&3],lim((int)cut_latch,CROP_FRAME_W)); cut_latch=0; }
    else if((v&0xFFF0u)==0x59B0u)ST(s_bx,lim((int)(v&15u),10));
    else if((v&0xFFF0u)==0x59C0u)ST(s_by,lim((int)(v&15u),10));
    else if((v&0xFFF8u)==0x59F0u)ST(s_bright,(v&7u)<=4u?(int)(v&7u):0);
    else if((v&0xFF00u)==0x5700u)ST(s_px,(int)(int8_t)(v&0xffu));
    else if((v&0xFF00u)==0x5600u)ST(s_py,(int)(int8_t)(v&0xffu));
    else return 0;
    __atomic_store_n(&p93_agaboot_last,v,__ATOMIC_RELAXED);
    __atomic_add_fetch(&p93_agaboot_commands,1u,__ATOMIC_RELAXED);
    return 1;
}

/* ---- the menu (Ctrl + Left Alt + F12), the Pi 4's list of display settings ---- */
enum { R_LOOK,R_SCALE,R_SIZE,R_SCAN,R_SHAPE,R_SOFTH,R_SOFTV,R_MASK,R_BRIGHT,R_CLOSE,R_N };
static const char *const row_name[R_N]={"LOOK","SCALE","SIZE","SCANLINES","SCAN SHAPE","SOFT H","SOFT V","CRT MASK","BRIGHTNESS","CLOSE"};
static volatile uint32_t p104_agastorm_visible,p104_agastorm_row;
volatile uint32_t p104_agastorm_requests,p104_agastorm_commands;
unsigned stormaga_pi5_osd_p104_visible(void){ return LD(p104_agastorm_visible); }
void stormaga_pi5_osd_p104_control(unsigned cmd){
    if(cmd==1u){ ST(p104_agastorm_visible,LD(p104_agastorm_visible)^1u); __atomic_add_fetch(&p104_agastorm_requests,1u,__ATOMIC_RELAXED); return; }
    if(!LD(p104_agastorm_visible))return;
    const uint32_t row=LD(p104_agastorm_row)%R_N;
    if(cmd==2u){ ST(p104_agastorm_row,(row+R_N-1u)%R_N); return; }
    if(cmd==3u){ ST(p104_agastorm_row,(row+1u)%R_N); return; }
    if(cmd==7u || (row==R_CLOSE && (cmd==5u||cmd==6u))){ ST(p104_agastorm_visible,0u); return; }
    if(cmd<4u || cmd>6u)return;
    const int d=cmd==4u?-1:1;
    switch(row){
    case R_LOOK: ST(s_look,(LD(s_look)+d+3)%3); break;
    case R_SCALE: ST(s_scale,(LD(s_scale)+d+8)%8); break;
    case R_SIZE: ST(s_zoom,(LD(s_zoom)+d+5)%5); break;
    case R_SCAN: ST(s_scan,lim(LD(s_scan)+d*5,100)); break;
    case R_SHAPE: { int n=(LD(s_shape)+d+5)%5; if(n==3)n=(n+d+5)%5; ST(s_shape,n); break; }
    case R_SOFTH: ST(s_soft_h,lim(LD(s_soft_h)+d*10,100)); break;
    case R_SOFTV: ST(s_soft_v,lim(LD(s_soft_v)+d*10,100)); break;
    case R_MASK: ST(s_mask,lim(LD(s_mask)+d,4)); break;
    case R_BRIGHT: ST(s_bright,(LD(s_bright)+d+5)%5); break;
    default: return;
    }
    __atomic_add_fetch(&p104_agastorm_commands,1u,__ATOMIC_RELAXED);
}

/* ---- geometry of one frame ---- */
typedef struct { uint32_t cx,cy,cw,ch,x,y,w,h; } geo_t;
/* everything the tables depend on */
typedef struct { geo_t g; int look,soft_h,soft_v,pct,shape,top,mask,bright; uint32_t disp_h; } key_t_;
static stormaga_p130_job_t job;
static geo_t G; static key_t_ K; static unsigned have_tables,nearest_h,row_next,rows_all;
static uint16_t xi[MAX_W]; static uint16_t xw[MAX_W][4];        /* first of four taps in the padded line; weights, sum 256 */
static uint8_t scan_row[MAX_H]; static uint16_t mask_k[MAX_W]; static uint8_t bright_lut[256];
static struct crop_auto autow={-1,0,0,0,0,0,0,0,0};

static void crop_of(int ntsc,geo_t *g){
    static const uint16_t pal[3][4]={{0,0,800,286},{74,10,720,272},{114,18,640,256}};
    static const uint16_t ntc[3][4]={{0,0,800,237},{74,10,720,227},{114,18,640,200}};
    const int zoom=LD(s_zoom),rows=ntsc?(int)CROP_ROWS_NTSC:(int)AGA_H;
    if(zoom==3){
        uint16_t c[4]; for(unsigned i=0;i<4u;i++)c[i]=(uint16_t)LD(s_cut[ntsc?1:0][i]);
        int x,y,w,h; crop_cut_rect(c,ntsc,&x,&y,&w,&h); g->cx=(uint32_t)x; g->cy=(uint32_t)y; g->cw=(uint32_t)w; g->ch=(uint32_t)h; return;
    }
    if(zoom==4 && autow.x0>=0){
        int y0=autow.y0,y1=autow.y1,x,w; if(y1>rows-1)y1=rows-1; if(y0>rows-64)y0=rows-64; if(y1<y0+63)y1=y0+63;
        crop_auto_span(autow.x0,autow.x1,&x,&w); g->cx=(uint32_t)x; g->cw=(uint32_t)w; g->cy=(uint32_t)y0; g->ch=(uint32_t)(y1-y0+1); return;
    }
    const int sz=zoom>2?1:zoom; const uint16_t *z=(ntsc?ntc:pal)[sz];
    int x=(int)z[0]-(zoom>2?0:LD(s_px)),y=(int)z[1]-(zoom>2?0:LD(s_py));
    if(x>(int)AGA_W-(int)z[2])x=(int)AGA_W-(int)z[2];
    if(x<0)x=0;
    if(y>rows-(int)z[3])y=rows-(int)z[3];
    if(y<0)y=0;
    g->cx=(uint32_t)x&~1u; g->cy=(uint32_t)y; g->cw=z[2]; g->ch=z[3];
}
static void fit(const stormaga_p130_job_t *j,geo_t *g,int pct,int shape){
    const uint32_t aw=j->w-j->w*(uint32_t)LD(s_bx)/100u,ah=j->h-j->h*(uint32_t)LD(s_by)/100u;
    const int m=LD(s_scale); uint32_t w=aw,h=ah;
    if(m!=2){
        static const uint8_t sh4[4][2]={{16,9},{16,10},{21,9},{32,9}};
        uint64_t sw=(uint64_t)g->cw*(m==3?500u:j->ntsc?430u:520u),sh=(uint64_t)g->ch*1000u;
        if(m>=4){ sw=sh4[m-4][0]; sh=sh4[m-4][1]; }
        /* a framebuffer that is not the shape of the display's mode is stretched on the way out */
        sw*=(uint64_t)j->w*j->disp_h; sh*=(uint64_t)j->h*j->disp_w;
        while((sw|sh)>>40){ sw>>=1; sh>>=1; }
        if(aw*sh<=ah*sw){ w=aw; h=(uint32_t)(aw*sh/sw); } else { h=ah; w=(uint32_t)(ah*sw/sh); }
        if(m==1 && h>=g->ch){ h=h/g->ch*g->ch; w=(uint32_t)(h*sw/sh); }
    }
    if(w>aw)w=aw;
    if(h>ah)h=ah;
    if((shape==2||shape==4) && pct){
        const uint32_t n=h/g->ch;
        if(n>=2u && n*g->ch!=h){ w=(uint32_t)((uint64_t)w*(n*g->ch)/h); h=n*g->ch; }
    }
    if(!w)w=1u;
    if(!h)h=1u;
    g->w=w; g->h=h; g->x=(j->w-w)/2u; g->y=(j->h-h)/2u;
}
/* Four weights (sum 256) for output pixel n of `out` made from `in` source pixels; returns the first tap, -1 to
 * in-1 plus one. kind 0 Sharp (exact share of each source pixel, softened towards a tent), 1 Mitchell-Netravali
 * without its small negative lobes, 2 TV, the mean of four. */
static uint32_t taps(uint32_t n,uint32_t in,uint32_t out,int kind,int soft,uint16_t w[4]){
    const int64_t p=((int64_t)(2u*n+1u)*in-out)*32768/(int64_t)out;           /* source position of the middle, 16.16 */
    const int32_t i=(int32_t)(p>>16),f=(int32_t)(p&0xffff);
    if(kind==2){ w[0]=w[1]=w[2]=w[3]=64u; return (uint32_t)(i+1); }
    const int32_t d[4]={65536+f,f,65536-f,131072-f};
    const int32_t step=(int32_t)(((uint64_t)in<<16)/out),st=step<65536?step:65536,hw=65536+soft*655;
    int64_t c[4]={0},sum=0; unsigned big=0u;
    for(unsigned k=0;k<4u;k++){
        int64_t v;
        if(kind==1){
            const int64_t x=d[k],x2=x*x>>16,x3=x2*x>>16;
            v=x<65536?(7*x3-12*x2+349525)/6:x<131072?(-7*x3/3+12*x2-20*x+699051)/6:0;
        }else{
            v=(int64_t)(32768+st/2-d[k])*65536/st; v=v<0?0:v>65536?65536:v;
            if(soft){ const int64_t t=d[k]>=hw?0:(int64_t)(hw-d[k])*65536/hw; v=(v*(100-soft)+t*soft)/100; }
        }
        c[k]=v<0?0:v; sum+=c[k]; if(c[k]>c[big])big=k;
    }
    if(sum<=0){ c[1]=sum=1; big=1u; }
    int32_t left=256;
    for(unsigned k=0;k<4u;k++){ w[k]=(uint16_t)((c[k]*256+sum/2)/sum); left-=w[k]; }
    w[big]=(uint16_t)(w[big]+left);
    return (uint32_t)(i+1);
}
static void scan_table(const key_t_ *k){
    static const uint8_t beam[33]={255,254,253,250,245,240,234,226,218,208,198,188,176,165,152,140,
        128,115,103,90,79,67,57,47,37,29,21,15,10,5,2,1,0};
    const uint32_t h=k->g.h,lines=k->g.ch,a=((uint32_t)k->pct*255u+50u)/100u;
    for(uint32_t r=0;r<h;r++)scan_row[r]=0u;
    if(!k->pct || h<2u*lines)return;
    if(!k->shape){
        for(uint32_t r=0;r<h;r++){
            const uint32_t lo=r*lines,hi=lo+lines,end=(lo/h+1u)*h,gap=end-lines,s=lo>gap?lo:gap,e=hi<end?hi:end;
            scan_row[r]=(uint8_t)(e>s?(a*(e-s)+lines/2u)/lines:0u);
        }
    }else for(uint32_t r=0;r<h;){
        const uint32_t l=((2u*r+1u)*lines)/(2u*h),r0=r;
        while(r<h && ((2u*r+1u)*lines)/(2u*h)==l)r++;
        const uint32_t n=r-r0;
        if(k->shape==4 && n>=3u){
            const uint32_t e=beam[(32u+n/2u)/n];
            for(uint32_t i=0;i<n;i++){ uint32_t q=((2u*i+1u)*32u+n/2u)/n; if(q>32u)q=64u-q; scan_row[r0+i]=(uint8_t)(e?a*beam[q]/e:a); }
        }else{
            const uint32_t want=(a*n*lines+h/2u)/h;
            scan_row[r-1u]=(uint8_t)(want>255u?255u:want);
            if(want>255u && n>=2u)scan_row[r-2u]=(uint8_t)(want-255u>255u?255u:want-255u);
        }
    }
    if(k->top)for(uint32_t r=0;r<h/2u;r++){ const uint8_t t=scan_row[r]; scan_row[r]=scan_row[h-1u-r]; scan_row[h-1u-r]=t; }
}
static int same_key(const key_t_ *a,const key_t_ *b){
    return a->g.cx==b->g.cx&&a->g.cy==b->g.cy&&a->g.cw==b->g.cw&&a->g.ch==b->g.ch&&a->g.x==b->g.x&&a->g.y==b->g.y&&a->g.w==b->g.w&&a->g.h==b->g.h&&
        a->look==b->look&&a->soft_h==b->soft_h&&a->soft_v==b->soft_v&&a->pct==b->pct&&a->shape==b->shape&&a->top==b->top&&a->mask==b->mask&&a->bright==b->bright&&a->disp_h==b->disp_h;
}

/* ---- rows ---- */
static uint32_t line_h[4][MAX_W]; static int32_t line_tag[4];
static uint32_t pad[AGA_W+5u],row_px[MAX_W];
static struct { uint32_t valid,base,dark; uint16_t w[4]; } last;
static const uint32_t *scaled_line(int32_t r){
    if(r<0)r=0;
    if(r>(int32_t)G.ch-1)r=(int32_t)G.ch-1;
    const unsigned slot=(unsigned)r&3u; uint32_t *o=line_h[slot];
    if(line_tag[slot]==r)return o;
    line_tag[slot]=r;
    const uint32_t *s=job.argb+(uintptr_t)(G.cy+(uint32_t)r)*AGA_W+G.cx;
    for(uint32_t x=0;x<G.cw;x++)pad[x+2u]=s[x];                             /* source pixel n at pad[n + 2], the edges repeated */
    pad[0]=pad[1]=pad[2]; pad[G.cw+2u]=pad[G.cw+3u]=pad[G.cw+4u]=pad[G.cw+1u];
    if(nearest_h){ for(uint32_t x=0;x<G.w;x++)o[x]=pad[xi[x]]&0xffffffu; return o; }
    for(uint32_t x=0;x<G.w;x++){
        const uint32_t *p=pad+xi[x]; const uint16_t *w=xw[x];
        const uint32_t rb=(p[0]&0xff00ffu)*w[0]+(p[1]&0xff00ffu)*w[1]+(p[2]&0xff00ffu)*w[2]+(p[3]&0xff00ffu)*w[3];
        const uint32_t g=((p[0]>>8)&0xffu)*w[0]+((p[1]>>8)&0xffu)*w[1]+((p[2]>>8)&0xffu)*w[2]+((p[3]>>8)&0xffu)*w[3];
        o[x]=((rb>>8)&0xff00ffu)|(g&0xff00u);
    }
    return o;
}
static inline uint32_t mul(uint32_t c,uint32_t k){ return (((c&0xff00ffu)*k>>8)&0xff00ffu)|(((c>>8)&0xffu)*k&0xff00u); }
int stormaga_p130_begin(const stormaga_p130_job_t *j){
    if(!j->dst||!j->argb||(j->depth!=16u&&j->depth!=32u)||j->order>1u||j->w<640u||j->h<400u||j->w>MAX_W||j->h>MAX_H||!j->disp_w||!j->disp_h)return -1;
    if(j->pitch<j->w*(j->depth/8u)||(uint64_t)j->pitch*j->h>j->bytes)return -2;
    job=*j;
    (void)crop_auto_track(&autow,job.ntsc?(int)CROP_ROWS_NTSC:(int)AGA_H,job.win_ok,job.x0,job.x1,job.y0,job.y1);
    key_t_ k={0}; const int ns=LD(s_nscan);
    k.look=LD(s_look); k.soft_h=LD(s_soft_h); k.soft_v=LD(s_soft_v); k.pct=job.ntsc&&ns>=0?ns:LD(s_scan);
    k.shape=LD(s_shape); k.top=LD(s_top); k.mask=LD(s_mask); k.bright=LD(s_bright); k.disp_h=j->h;
    crop_of(job.ntsc,&k.g); fit(&job,&k.g,k.pct,k.shape); G=k.g;
    if(!have_tables || !same_key(&k,&K)){
        nearest_h=k.look==0&&!k.soft_h&&G.w%G.cw==0u;
        for(uint32_t x=0;x<G.w;x++){
            xi[x]=(uint16_t)taps(x,G.cw,G.w,k.look,k.soft_h,xw[x]);
            if(nearest_h)xi[x]=(uint16_t)((2u*x+1u)*G.cw/(2u*G.w)+2u);
        }
        scan_table(&k);
        static const uint8_t alpha[5]={0,64,128,192,255}; const uint32_t period=j->h>1440u?6u:3u;
        for(uint32_t x=0;x<G.w;x++)mask_k[x]=(uint16_t)(x%period>=period-period/3u?256u-alpha[k.mask]-(alpha[k.mask]>>7):256u);
        static const uint8_t light[5]={100,110,120,135,150};
        for(uint32_t v=0;v<256u;v++){ const uint32_t n=v*light[k.bright]/100u; bright_lut[v]=(uint8_t)(n>255u?255u:n); }
        K=k; have_tables=1u;
    }
    for(unsigned i=0;i<4u;i++)line_tag[i]=-1;
    last.valid=0u; row_next=0u; rows_all=job.h;
    return 0;
}

static const char osd_chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ %:.-<>/()";
static const uint8_t osd_font[][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},   /* 0 1 */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},   /* 2 3 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},   /* 4 5 */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},   /* 6 7 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},   /* 8 9 */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},   /* A B */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C},   /* C D */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},   /* E F */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},   /* G H */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},   /* I J */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},   /* K L */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x11,0x19,0x15,0x13,0x11,0x11},   /* M N */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},   /* O P */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},   /* Q R */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},   /* S T */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},   /* U V */
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},   /* W X */
    {0x11,0x11,0x11,0x0A,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},   /* Y Z */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x18,0x19,0x02,0x04,0x08,0x13,0x03},   /* space % */
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},   /* : . */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, {0x02,0x04,0x08,0x10,0x08,0x04,0x02},   /* - < */
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, {0x00,0x01,0x02,0x04,0x08,0x10,0x00},   /* > / */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, {0x08,0x04,0x02,0x02,0x02,0x04,0x08},   /* ( ) */
};

static unsigned glyph_of(char c){
    if(c>='a'&&c<='z')c=(char)(c-32);
    for(unsigned i=0;osd_chars[i];i++)if(osd_chars[i]==c)return i;
    return 36u;
}
/* the part of a text that falls on row y (text top at ty), 12 x 14 pixels a character */
static void osd_text(uint32_t *o,uint32_t y,uint32_t ty,uint32_t x,const char *s,uint32_t col){
    if(y<ty||y>=ty+14u)return;
    const unsigned r=(y-ty)/2u;
    for(;*s && x+10u<job.w;s++,x+=12u){
        const uint8_t bits=osd_font[glyph_of(*s)][r];
        for(unsigned c=0;c<5u;c++)if(bits&(0x10u>>c))o[x+2u*c]=o[x+2u*c+1u]=col;
    }
}
static char *num(char *p,uint32_t v){ char t[10]; int n=0; do t[n++]=(char)('0'+v%10u); while((v/=10u)); while(n)*p++=t[--n]; *p=0; return p; }
static char *str(char *p,const char *s){ while(*s)*p++=*s++; *p=0; return p; }
static void osd_row(uint32_t *o,uint32_t y){
    enum { BW=560u,BH=82u+24u*R_N };
    if(job.w<BW||job.h<BH)return;
    const uint32_t x0=(job.w-BW)/2u,y0=(job.h-BH)/2u;
    if(y<y0||y>=y0+BH)return;
    const uint32_t bg=y<y0+3u?0x37b7dfu:0x071523u;
    for(uint32_t x=x0;x<x0+BW;x++)o[x]=bg;
    osd_text(o,y,y0+10u,x0+16u,"AGASTORM  PI5 VIDEO",0xeffaffu);
    char b[48],*p=str(b,"SCREEN "); p=num(p,job.disp_w); p=str(p,"X"); p=num(p,job.disp_h); p=str(p,"  VIC "); p=num(p,job.vic&127u); p=str(p,"  ");
    p=num(p,job.depth); str(p," BIT");
    osd_text(o,y,y0+30u,x0+16u,b,0x95c4d4u);
    p=str(b,"PICTURE "); p=num(p,G.cw); p=str(p,"X"); p=num(p,G.ch); p=str(p," TO "); p=num(p,G.w); p=str(p,"X"); p=num(p,G.h); str(p,job.ntsc?"  NTSC":"  PAL");
    osd_text(o,y,y0+50u,x0+16u,b,0x95c4d4u);
    if(y<y0+74u)return;
    const uint32_t r=(y-y0-74u)/24u,ry=y0+74u+24u*r; if(r>=R_N)return;
    const uint32_t sel=LD(p104_agastorm_row)%R_N;
    if(r==sel && y<ry+22u)for(uint32_t x=x0+12u;x<x0+BW-12u;x++)o[x]=0x17506cu;
    static const char *const looks[3]={"SHARP","SMOOTH","TV"},*const scales[8]={"4:3","INTEGER","FILL","SQUARE","16:9","16:10","21:9","32:9"},
        *const sizes[5]={"FULL","TV","NORMAL","CUSTOM","AUTO"},*const shapes[5]={"EVEN","CRISP","WHOLE","EVEN","BEAM"},*const lights[5]={"100%","110%","120%","135%","150%"};
    const char *v=b; b[0]=0;
    switch(r){
    case R_LOOK: v=looks[lim(LD(s_look),2)]; break;
    case R_SCALE: v=scales[LD(s_scale)&7]; break;
    case R_SIZE: v=sizes[lim(LD(s_zoom),4)]; break;
    case R_SCAN: str(num(b,(uint32_t)LD(s_scan)),"%"); break;
    case R_SHAPE: v=shapes[lim(LD(s_shape),4)]; break;
    case R_SOFTH: str(num(b,(uint32_t)LD(s_soft_h)),"%"); break;
    case R_SOFTV: str(num(b,(uint32_t)LD(s_soft_v)),"%"); break;
    case R_MASK: str(num(b,25u*(uint32_t)LD(s_mask)),"%"); break;
    case R_BRIGHT: v=lights[lim(LD(s_bright),4)]; break;
    default: v="ESC"; break;
    }
    osd_text(o,y,ry+4u,x0+22u,r==sel?">":" ",0xffd86au);
    osd_text(o,y,ry+4u,x0+44u,row_name[r],0xe7f3ffu);
    osd_text(o,y,ry+4u,x0+350u,v,0x8be0ffu);
}
#if __BYTE_ORDER__==__ORDER_BIG_ENDIAN__
#define LE16(v) __builtin_bswap16(v)
#define LE32(v) __builtin_bswap32(v)
#else
#define LE16(v) (v)
#define LE32(v) (v)
#endif
/* The next row of the frame, finished in the framebuffer (the caller cleans the cache). Returns the rows left. */
unsigned stormaga_p130_row(void){
    if(row_next>=rows_all)return 0u;
    const uint32_t y=row_next++; uint32_t *const o=row_px;
    const int menu=LD(p104_agastorm_visible)!=0u;
    if(y<G.y||y>=G.y+G.h){ for(uint32_t x=0;x<job.w;x++)o[x]=0u; last.valid=0u; }
    else{
        const uint32_t n=y-G.y,dark=scan_row[n]; uint16_t w[4];
        const uint32_t t=taps(n,G.ch,G.h,K.look?1:0,K.soft_v,w);            /* TV blends across only; rows as Smooth */
        if(!(last.valid && !menu && last.base==t && last.dark==dark && last.w[0]==w[0] && last.w[1]==w[1] && last.w[2]==w[2] && last.w[3]==w[3])){
            for(uint32_t x=0;x<G.x;x++)o[x]=0u;
            for(uint32_t x=G.x+G.w;x<job.w;x++)o[x]=0u;
            uint32_t *d=o+G.x; const int32_t r=(int32_t)t-1;
            unsigned one=4u; for(unsigned k=0;k<4u;k++)if(w[k]==256u)one=k;
            if(one<4u){ const uint32_t *a=scaled_line(r-1+(int32_t)one); for(uint32_t x=0;x<G.w;x++)d[x]=a[x]; }
            else{
                const uint32_t *l[4]; uint32_t q[4]; unsigned m=0;
                for(unsigned k=0;k<4u;k++)if(w[k]){ l[m]=scaled_line(r-1+(int32_t)k); q[m++]=w[k]; }
                while(m<4u){ l[m]=l[0]; q[m++]=0u; }
                const uint32_t *const a=l[0],*const b=l[1],*const c=l[2],*const e=l[3];
                if(!q[2])for(uint32_t x=0;x<G.w;x++){
                    const uint32_t rb=(a[x]&0xff00ffu)*q[0]+(b[x]&0xff00ffu)*q[1],g=((a[x]>>8)&0xffu)*q[0]+((b[x]>>8)&0xffu)*q[1];
                    d[x]=((rb>>8)&0xff00ffu)|(g&0xff00u);
                }
                else for(uint32_t x=0;x<G.w;x++){
                    const uint32_t rb=(a[x]&0xff00ffu)*q[0]+(b[x]&0xff00ffu)*q[1]+(c[x]&0xff00ffu)*q[2]+(e[x]&0xff00ffu)*q[3];
                    const uint32_t g=((a[x]>>8)&0xffu)*q[0]+((b[x]>>8)&0xffu)*q[1]+((c[x]>>8)&0xffu)*q[2]+((e[x]>>8)&0xffu)*q[3];
                    d[x]=((rb>>8)&0xff00ffu)|(g&0xff00u);
                }
            }
            if(K.bright)for(uint32_t x=0;x<G.w;x++)d[x]=(uint32_t)bright_lut[(d[x]>>16)&255u]<<16|(uint32_t)bright_lut[(d[x]>>8)&255u]<<8|bright_lut[d[x]&255u];
            if(dark){ const uint32_t k=256u-dark-(dark>>7); for(uint32_t x=0;x<G.w;x++)d[x]=mul(d[x],k); }
            if(K.mask)for(uint32_t x=0;x<G.w;x++)d[x]=mul(d[x],mask_k[x]);
            last.valid=!menu; last.base=t; last.dark=dark; for(unsigned k=0;k<4u;k++)last.w[k]=w[k];
        }
    }
    if(menu){ osd_row(o,y); last.valid=0u; }
    uint8_t *const out=(uint8_t*)job.dst+(uintptr_t)y*job.pitch;
    if(job.depth==32u){                                                       /* alpha solid: the plane may use it */
        uint32_t *p=(uint32_t*)(void*)out;
        if(!job.order)for(uint32_t x=0;x<job.w;x++)p[x]=LE32(0xff000000u|o[x]);
        else for(uint32_t x=0;x<job.w;x++){ const uint32_t c=o[x]; p[x]=LE32(0xff000000u|(c&0xff00u)|(c>>16)|((c&0xffu)<<16)); }
    }else{
        uint16_t *p=(uint16_t*)(void*)out;
        for(uint32_t x=0;x<job.w;x++){
            uint32_t c=o[x]; if(job.order)c=(c&0xff00u)|((c>>16)&0xffu)|((c&0xffu)<<16);
            p[x]=LE16((uint16_t)(((c>>8)&0xf800u)|((c>>5)&0x7e0u)|((c>>3)&0x1fu)));
        }
    }
    return rows_all-row_next;
}
int stormaga_pi5_video_blit(volatile void *dst,uint32_t dst_bytes,uint32_t pitch,uint32_t width,uint32_t height,uint32_t depth,uint32_t order,const uint32_t *argb){
    const stormaga_p130_job_t j={.dst=(void*)(uintptr_t)dst,.argb=argb,.bytes=dst_bytes,.pitch=pitch,.w=width,.h=height,.depth=depth,.order=order,.disp_w=width,.disp_h=height};
    const int rc=stormaga_p130_begin(&j); if(rc)return rc;
    while(stormaga_p130_row()){}
    return 0;
}
