/* SPDX-License-Identifier: GPL-2.0-only
 * USB gamepads -> Amiga joystick ports. Report decoding is the EMU68AGA Pi 3 V1.125 code
 * (pad/ directory, unchanged): HID by report descriptor, ShanWan 2563:0576, Xbox 360 wired
 * and wireless receiver, Xbox One. First pad = joystick port, second = mouse port. */
#include <stdint.h>
#include "support.h"
#include "h6_pad.h"
#include "pad/frf_r19_hid_descriptor.h"
#include "pad/frf_xpad_360_wireless.h"
#include "pad/frf_r33_id02.h"
#include "pad/frf_r27_220d.h"
extern int frf_r20_decode(const uint8_t *p,uint16_t size,uint16_t *joy,uint32_t *buttons); /* pad/frf_r20_hardware_profile.c */
#define N 8u
typedef struct { uint8_t kind,hc,addr,ifn,on; uint16_t joy[5]; uint32_t btn; struct frf_hid_map map; } pad_t;
static pad_t pads[N];
volatile uint32_t h6_pad_port[2];
static int16_t s16(const uint8_t *b){ return (int16_t)(uint16_t)(b[0]|(unsigned)b[1]<<8); }
static uint16_t joy(int l,int r,int u,int d)
{
    if(l&&r)l=r=0;
    if(u&&d)u=d=0;
    return (uint16_t)((l?0x200u:0u)|((!l!=!u)?0x100u:0u)|(r?2u:0u)|((!r!=!d)?1u:0u));
}
static int same(const pad_t *a,const pad_t *b)     /* interfaces of one physical pad */
{
    return a->hc==b->hc && a->addr==b->addr && (a->kind!=PAD_X360W || a->ifn==b->ifn);
}
static void publish(void)
{
    uint32_t out[2]={0,0}; const pad_t *own[2]={0,0}; unsigned n=0;
    for(unsigned i=0;i<N;i++){
        const pad_t *p=&pads[i]; if(!p->kind||!p->on)continue;
        unsigned k=0; while(k<n && !same(own[k],p))k++;
        if(k==n){ if(n==2u)continue; own[n++]=p; }
        const unsigned port=k?0u:1u; uint16_t j=(uint16_t)out[port];
        for(unsigned r=0;r<5u;r++)j=frf_r33_merge_joy(j,p->joy[r]);
        out[port]=(out[port]&0xffff0000u)|j|((p->btn&7u)<<16);
    }
    __atomic_store_n(&h6_pad_port[0],out[0],__ATOMIC_RELEASE);
    __atomic_store_n(&h6_pad_port[1],out[1],__ATOMIC_RELEASE);
}
int h6_pad_hid_kind(unsigned vid,unsigned pid)
{
    if(vid==0x2563u && (pid==0x0575u||pid==0x0576u))return PAD_SHANWAN;   /* DYONDER receiver: 0575 waiting, 0576 synced */
    if(vid==0x220du && pid==0x330cu)return PAD_220D;
    if(vid==0x057eu && pid==0x2009u)return PAD_SWITCH;                    /* Switch Pro and receivers using its number */
    return 0;
}
int h6_pad_vendor_kind(unsigned vid,unsigned ifn,unsigned cls,unsigned sub,unsigned proto)
{
    if(cls!=0xffu)return 0;
    if(sub==0x5du && proto==1u)return PAD_X360;
    if(sub==0x5du && proto==0x81u)return PAD_X360W;
    if(sub==0x47u && proto==0xd0u && !ifn && (vid==0x045eu||vid==0x146bu||vid==0x2dc8u))return PAD_GIP;
    return 0;
}
int h6_pad_add(unsigned hc,unsigned addr,unsigned ifn,int kind,const uint8_t *desc,unsigned dlen)
{
    for(unsigned i=0;i<N;i++){
        pad_t *p=&pads[i]; if(p->kind)continue;
        memset(p,0,sizeof(*p));
        if(kind!=PAD_X360 && kind!=PAD_X360W && kind!=PAD_GIP && !frf_hid_gamepad_parse(&p->map,desc,(uint16_t)dlen)){
            if(kind==PAD_HID)return -1;
            memset(&p->map,0,sizeof(p->map));              /* known pad: fixed layouts below */
        }
        p->hc=(uint8_t)hc; p->addr=(uint8_t)addr; p->ifn=(uint8_t)ifn; p->on=kind!=PAD_X360W; p->kind=(uint8_t)kind;
        publish(); return (int)i;
    }
    return -1;
}
void h6_pad_clear(unsigned hc){ for(unsigned i=0;i<N;i++)if(pads[i].hc==hc)pads[i].kind=0; publish(); }
static int by_descriptor(pad_t *p,const uint8_t *b,unsigned n)
{
    uint16_t j=0; int f=0; uint32_t st=0,have=0;
    if(!p->map.valid || !frf_hid_gamepad_decode(&p->map,b,(uint16_t)n,&j,&f))return 0;
    const unsigned id=p->map.has_ids?b[0]:0u;
    if(frf_hid_gamepad_report_capabilities(&p->map,(uint8_t)id)&1u)p->joy[id<4u?id:4u]=j;
    if(frf_hid_gamepad_decode_buttons_ordered(&p->map,b,(uint16_t)n,&st,&have))p->btn=(p->btn&~have)|(st&have);
    return 1;
}
int h6_pad_report(int slot,const uint8_t *b,unsigned n)
{
    if(slot<0||slot>=(int)N||!pads[slot].kind||!n)return 0;
    pad_t *p=&pads[slot]; int joined=0;
    switch(p->kind){
    case PAD_HID: if(!by_descriptor(p,b,n))return 0; break;
    case PAD_220D: {
        uint16_t j=0; int f=0;
        if(by_descriptor(p,b,n))break;
        if(frf_r27_decode(b,n,&j,&f)){ p->joy[1]=j; p->btn=f?1u:0u; }
        else if(frf_r33_id02(b,n,&j))p->joy[2]=j;
        else if(frf_r37_id03(b,n,&j))p->joy[3]=j;
        else return 0;
        break; }
    case PAD_SWITCH: {                                     /* Pi 4 R143/R167C: A fire 1, B fire 2, X fire 3 */
        uint16_t j=0;
        if((b[0]==0x30u||b[0]==0x21u) && n>=12u){
            const int x=(int)(b[6]|(b[7]&15u)<<8)-2048,y=(int)(b[7]>>4|(unsigned)b[8]<<4)-2048;
            p->btn=((b[3]&8u)?1u:0u)|((b[3]&4u)?2u:0u)|((b[3]&2u)?4u:0u);
            p->joy[0]=joy((b[5]&8u)||x<-500,(b[5]&4u)||x>500,(b[5]&2u)||y>500,(b[5]&1u)||y<-500);
        }else if(b[0]==0x3fu && n>=12u){
            const unsigned h=b[3]&15u; const int x=(int)(b[4]|(unsigned)b[5]<<8)-32768,y=(int)(b[6]|(unsigned)b[7]<<8)-32768;
            p->btn=((b[1]&8u)?1u:0u)|((b[1]&4u)?2u:0u)|((b[1]&2u)?4u:0u);
            p->joy[0]=joy(x<-8000||h==5||h==6||h==7,x>8000||h==1||h==2||h==3,y<-8000||h==0||h==1||h==7,y>8000||h==3||h==4||h==5);
        }else if(by_descriptor(p,b,n))break;
        else if(b[0]==0u && frf_r20_decode(b,(uint16_t)n,&j,&p->btn))p->joy[0]=j;   /* 24-byte receiver */
        else return 0;
        break; }
    case PAD_SHANWAN: {
        if(b[0]==5u)return 0;                              /* its mouse half */
        if(n!=10u||b[0]!=1u){ if(!by_descriptor(p,b,n))return 0; break; }
        const unsigned h=b[3]&15u; const int x=(int)b[4]-128,y=(int)b[5]-128;
        p->btn=(uint32_t)b[1]|((uint32_t)(b[2]&0x7fu)<<8);
        p->joy[0]=joy(x<-36||h==5||h==6||h==7,x>36||h==1||h==2||h==3,y<-36||h==0||h==1||h==7,y>36||h==3||h==4||h==5);
        break; }
    case PAD_X360: case PAD_X360W: {
        frf_xpad_360_buttons v; int on=0;
        if(p->kind==PAD_X360W && frf_xpad_360_receiver_presence(b,(uint16_t)n,&on)){
            joined=on&&!p->on; p->on=(uint8_t)on; if(!on){ p->btn=0; p->joy[0]=0; }
            break;
        }
        if(!frf_xpad_360_unpack(p->kind==PAD_X360W,b,(uint16_t)n,&v))return 0;
        joined=!p->on; p->on=1;
        p->btn=(uint32_t)v.face>>4;                    /* A fire 1, B fire 2, X fire 3 */
        p->joy[0]=joy((v.dpad&4)||v.x<-10000,(v.dpad&8)||v.x>10000,(v.dpad&1)||v.y>10000,(v.dpad&2)||v.y<-10000);
        break; }
    case PAD_GIP: {
        if(n<18u||b[0]!=0x20u)return 0;
        const int x=s16(b+10),y=s16(b+12); const unsigned d=b[5]&15u;
        p->btn=(uint32_t)b[4]>>4;
        p->joy[0]=joy((d&4)||x<-10000,(d&8)||x>10000,(d&1)||y>10000,(d&2)||y<-10000);
        break; }
    }
    publish(); return joined;
}
