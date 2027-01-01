/* SPDX-License-Identifier: MIT
 * Pi5 boot-keyboard to Amiga raw-key transport.
 * Byte-only SPSC queue at previously unused mailbox offset 0xc00.
 * Producer owns head, consumer tail. Each accepted USB report is
 * reconciled atomically; full queue retains prior state for retry.
 */
#ifndef PI5_KBD203_H
#define PI5_KBD203_H
#include "pi5_usb_ring_v130.h"
#define KBD_STATUS203 0xc00u
#define KBD_HEAD203 0xc01u
#define KBD_TAIL203 0xc02u
#define KBD_DATA203 0xc10u
#define KBD_MASK203 127u
typedef struct {uint8_t down[128];} pi5_kbd_state203;
static inline int pi5_kbd_map203(uint8_t key){
    static const uint8_t letters[]={0x20,0x35,0x33,0x22,0x12,0x23,0x24,0x25,
      0x17,0x26,0x27,0x28,0x37,0x36,0x18,0x19,0x10,0x13,0x21,0x14,0x16,
      0x34,0x11,0x32,0x15,0x31};
    if(key>=4&&key<=29)return letters[key-4];
    if(key>=30&&key<=39)return key-29;
    if(key>=58&&key<=67)return 0x50+key-58;
    switch(key){
    case 40:return 0x44;case 41:return 0x45;case 42:return 0x41;
    case 43:return 0x42;case 44:return 0x40;case 45:return 0x0b;
    case 46:return 0x0c;case 47:return 0x1a;case 48:return 0x1b;
    case 49:case 50:return 0x0d;case 51:return 0x29;case 52:return 0x2a;
    case 53:return 0x00;case 54:return 0x38;case 55:return 0x39;
    case 56:return 0x3a;case 57:return 0x62;case 76:return 0x46;
    case 79:return 0x4e;case 80:return 0x4f;case 81:return 0x4d;
    case 82:return 0x4c;case 84:return 0x5c;case 85:return 0x5d;
    case 86:return 0x4a;case 87:return 0x5e;case 88:return 0x43;
    case 89:return 0x1d;case 90:return 0x1e;case 91:return 0x1f;
    case 92:return 0x2d;case 93:return 0x2e;case 94:return 0x2f;
    case 95:return 0x3d;case 96:return 0x3e;case 97:return 0x3f;
    case 98:return 0x0f;case 99:return 0x3c;case 100:return 0x30;
    case 117:return 0x5f;default:return -1;
    }
}
static inline int pi5_kbd_report203(volatile pi5_usb_ring_v130_t *r,
             pi5_kbd_state203 *old,const uint8_t *report,unsigned len){
    if(len!=8)return -1;
    /* Rollover/error reports are not all-keys-up events. */
    for(unsigned i=2;i<8;i++)if(report[i]>=1&&report[i]<=3)return -1;
    uint8_t next[128]={0};
    /* USB HID modifiers: LCtrl,LShift,LAlt,LGUI,Rctrl,RShift,RAlt,RGUI.
       LGUI/MS=0x66 LAmiga; RGUI/MS=0x67 RAmiga. */
    static const uint8_t mods[]={0x63,0x60,0x64,0x66,0x63,0x61,0x65,0x67};
    for(unsigned i=0;i<8;i++)if(report[0]&(1u<<i))next[mods[i]]=1;
    for(unsigned i=2;i<8;i++){
        int k=pi5_kbd_map203(report[i]);if(k>=0)next[k]=1;
    }
    unsigned count=0;
    for(unsigned i=0;i<128;i++)count+=old->down[i]!=next[i];
    unsigned head=r->b[KBD_HEAD203]&127u;
    pi5_usb_ring_barrier_v130();
    unsigned tail=r->b[KBD_TAIL203]&127u;
    if(count>((tail-head-1u)&127u))return 0;
    /* Release ordinary keys before their modifiers; press modifiers
       before ordinary keys. A single Shift+A report must type capital A. */
    for(unsigned pass=0;pass<4;pass++)for(unsigned i=0;i<128;i++){
        unsigned modifier=(i>=0x60u && i<=0x67u);
        unsigned phase=next[i]?(modifier?2u:3u):(modifier?1u:0u);
        if(old->down[i]!=next[i] && phase==pass){
            r->b[KBD_DATA203+head]=(uint8_t)(i|(next[i]?0u:0x80u));
            head=(head+1u)&127u;
        }
    }
    for(unsigned i=0;i<128;i++)old->down[i]=next[i];
    pi5_usb_ring_barrier_v130();r->b[KBD_HEAD203]=(uint8_t)head;
    return 1;
}
static inline int pi5_kbd_take203(volatile pi5_usb_ring_v130_t *r,uint8_t *raw){
    unsigned tail=r->b[KBD_TAIL203]&127u;
    pi5_usb_ring_barrier_v130();
    if(tail==(r->b[KBD_HEAD203]&127u))return 0;
    *raw=r->b[KBD_DATA203+tail];
    pi5_usb_ring_barrier_v130();
    r->b[KBD_TAIL203]=(uint8_t)((tail+1u)&127u);return 1;
}
static inline uint8_t pi5_kbd_wire203(uint8_t raw){
    return (uint8_t)~((raw<<1)|(raw>>7));
}
/* CIA-A serial-byte handshake. Guest CRA bit 6 must go output then
 * input before a second key is delivered. No timer-invented key event. */
typedef struct {uint8_t sdr,waiting,high;uint64_t next_poll;} pi5_kbd_cia203;
static inline void pi5_kbd_cra203(pi5_kbd_cia203 *k,uint8_t value){
    if(!k->waiting)return;
    if(value&0x40u)k->high=1;
    else if(k->high){k->waiting=0;k->high=0;}
}
#endif
