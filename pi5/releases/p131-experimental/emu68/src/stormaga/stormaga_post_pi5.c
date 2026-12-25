/* SPDX-License-Identifier: GPL-2.0-only
 * P131 boot screen: AGA-STORM's POST panel (arm/aga_hvs.c, r94_post_panel): dark boxes with a cyan frame on the
 * right, Topaz, white names, values in green (good), amber (attention) or cyan (plain data). Laid out on 1280 x 720
 * and scaled to the screen; the artwork stays free above and to the left. */
#include "stormaga_post_pi5.h"
extern const uint8_t topaz8_chardata[]; extern const uint32_t topaz8_charloc[];
#define BG 0x081014u
#define WHITE 0xe0e8e0u
#define GREEN 0x42e898u
#define AMBER 0xffc04au
#define CYAN 0x59cfffu
static const stormaga_post_t *P; static stormaga_post_rect_t R;
static void box(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint32_t c){
    const uint32_t x0=x*P->w/1280u,x1=(x+w)*P->w/1280u,y0=y*P->h/720u,y1=(y+h)*P->h/720u;
    if(x1>x0 && y1>y0)R(x0,y0,x1-x0,y1-y0,(uint8_t)(c>>16),(uint8_t)(c>>8),(uint8_t)c);
}
static uint32_t text(uint32_t x,uint32_t y,const char *s,uint32_t c){
    for(;*s && x+8u<=1280u;s++,x+=8u){
        const uint8_t ch=(uint8_t)*s; if(ch<=32u||ch>126u)continue;
        const uint8_t *g=topaz8_chardata+((topaz8_charloc[ch-32u]>>16)>>3);
        for(uint32_t r=0;r<8u;r++,g+=192)for(uint32_t i=0;i<8u;){
            if(!(*g&(0x80u>>i))){ i++; continue; }
            uint32_t n=1; while(i+n<8u && (*g&(0x80u>>(i+n))))n++;
            box(x+i,y+2u*r,n,2u,c); i+=n;
        }
    }
    return x;
}
static uint32_t hex(uint32_t x,uint32_t y,uint32_t v,unsigned d,uint32_t c){
    char s[9]; for(unsigned i=0;i<d;i++)s[i]="0123456789ABCDEF"[(v>>(4u*(d-1u-i)))&15u]; s[d]=0; return text(x,y,s,c);
}
static uint32_t dec(uint32_t x,uint32_t y,uint32_t v,uint32_t c){
    char t[11],s[11]; unsigned n=0,i=0; do t[n++]=(char)('0'+v%10u); while((v/=10u)); while(n)s[i++]=t[--n]; s[i]=0; return text(x,y,s,c);
}
static void frame(uint32_t x,uint32_t y,uint32_t w,uint32_t h){
    box(x,y,w,h,BG); box(x,y,w,2,CYAN); box(x,y+h-2u,w,2,CYAN); box(x,y,2,h,CYAN); box(x+w-2u,y,2,h,CYAN);
}
static unsigned count(const char *k){
    unsigned n=0;
    for(unsigned i=0;i<8u;i++)for(const char *s=P->dev[i];*s;s++){ unsigned j=0; while(k[j] && s[j]==k[j])j++; if(!k[j]){ n++; break; } }
    return n;
}
static void field(uint32_t x,uint32_t y,const char *name,const char *key){
    const unsigned n=count(key); text(x,y,name,WHITE); dec(x+112u,y,n,n?GREEN:AMBER);
}
void stormaga_post_draw(const stormaga_post_t *p,stormaga_post_rect_t rect){
    P=p; R=rect;
    if(p->w<640u||p->h<400u)return;
    enum { X=850, W=412, A=296, AH=188, B=494, BH=200 };
    const uint32_t l=X+12,c=X+212; uint32_t y=A+8,x;
    frame(X,A,W,AH);
    text(l,y,p->build,CYAN); box(X+8,y+20u,W-16,1,0x32526bu); y+=26u;
    text(l,y,"USB HOST:",WHITE); text(l+112u,y,p->fault?"STOPPED":p->online?"ONLINE":"STARTING",p->online&&!p->fault?GREEN:AMBER);
    text(c,y,"ERROR:",WHITE); hex(c+112u,y,p->err,2,p->err?AMBER:GREEN); y+=20u;
    if(p->fault){
        text(l,y,"CPU1 ESR:",WHITE); hex(l+112u,y,p->esr,8,AMBER); y+=20u;
        text(l,y,"CPU1 ELR:",WHITE); hex(l+112u,y,p->elr,8,AMBER); y+=20u;
        text(l,y,"CPU1 FAR:",WHITE); x=hex(l+112u,y,p->far_hi,8,AMBER); hex(x,y,p->far_lo,8,AMBER); y+=20u;
    }else{
        field(l,y,"KEYBOARD:","KBD"); field(c,y,"MOUSE:","MOUSE"); y+=20u;
        field(l,y,"GAMEPAD:","PAD"); field(c,y,"HUBS:","HUB"); y+=20u;
        field(l,y,"DRIVES:","DISK"); field(c,y,"MIDI:","MIDI"); y+=20u;
    }
    text(l,y,"PAD ID:",WHITE); x=hex(l+112u,y,p->pad_id>>16,4,CYAN); x=text(x,y,":",CYAN); hex(x,y,p->pad_id&0xffffu,4,CYAN);
    text(c,y,"HDMI SOUND:",WHITE); if(p->audio==20u)text(c+112u,y,"ON",GREEN); else hex(c+112u,y,p->audio,4,AMBER); y+=20u;
    text(l,y,"SCREEN:",WHITE); x=dec(l+112u,y,p->w,CYAN); x=text(x,y,"X",CYAN); x=dec(x,y,p->h,CYAN); x=text(x+16u,y,"VIC ",WHITE); x=dec(x,y,p->vic&127u,CYAN);
    x=dec(x+16u,y,p->depth,CYAN); text(x,y," BIT",WHITE); y+=24u;
    const uint32_t s=p->stage>8u?8u:p->stage;
    box(l,y,W-24,10,0x142f3fu); box(l,y,(W-24)*s/8u,10,0x35b8d2u);
    frame(X,B,W,BH);
    text(l,B+8,"USB DEVICES",CYAN); box(X+8,B+28,W-16,1,0x32526bu);
    for(unsigned i=0;i<8u;i++){                     /* "U0.1.3       046D:C077 LS MOUSE": the path takes 9 here, not 13 */
        char o[50]; unsigned n=0; const char *d=p->dev[i];
        const int list=d[0]&&d[1]&&d[2]=='.';
        for(unsigned k=0;k<63u && d[k] && n<48u;k++){ if(list && k>=9u && k<13u && d[k]==' ')continue; o[n++]=d[k]; }
        while(n && o[n-1u]==' ')n--;
        o[n]=0; text(l,B+34+20u*i,o,list?WHITE:AMBER);
    }
    if(!p->dev[0][0]||p->dev[0][0]==' ')text(l,B+34,p->online?"NOTHING PLUGGED IN":"LOOKING FOR DEVICES...",AMBER);
}
