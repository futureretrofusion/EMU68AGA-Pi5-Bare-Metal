/* SPDX-License-Identifier: MIT
 * This wire protocol is ready for LE RP1 xHCI -> BE native Emu68 JIT,
 * but physical RP1 host/IRQ is not yet present in EMU68AGA v1.29.
 */
#include "pi5_usb_mouse_transport_v129.h"
static uint32_t get32(const pi5_mouse_wire_v129_t *p){
 return ((uint32_t)p->bytes[4]<<24)|((uint32_t)p->bytes[5]<<16)|
        ((uint32_t)p->bytes[6]<<8)|p->bytes[7];
}
int pi5_mouse_wire_publish_v129(pi5_mouse_wire_v129_t *p,
 uint32_t seq,const uint8_t *hid,size_t len,int8_t wheel)
{
 if(!p || !hid || (len!=3u && len!=4u) ||
    (hid[0]&~7u) || !seq)return -1;
 p->bytes[0]=0; /* invalidate before each write */
 __atomic_thread_fence(__ATOMIC_RELEASE);
 p->bytes[1]=0;
 p->bytes[2]=1; /* ABI version */
 p->bytes[3]=0;
 p->bytes[4]=(uint8_t)(seq>>24);
 p->bytes[5]=(uint8_t)(seq>>16);
 p->bytes[6]=(uint8_t)(seq>>8);
 p->bytes[7]=(uint8_t)seq;
 p->bytes[8]=hid[0];
 p->bytes[9]=hid[1];
 p->bytes[10]=hid[2];
 p->bytes[11]=(uint8_t)(len==4u ? hid[3] : (uint8_t)wheel);
 uint8_t check=0xa5u;
 for(unsigned i=2;i<=11;i++)check=(uint8_t)(check^p->bytes[i]);
 p->bytes[12]=check;
 __atomic_thread_fence(__ATOMIC_RELEASE);
 p->bytes[1]=PI5_U129_MOUSE_MAGIC_1;
 __atomic_thread_fence(__ATOMIC_RELEASE);
 p->bytes[0]=PI5_U129_MOUSE_MAGIC_0;
 return 0;
}
int pi5_mouse_wire_consume_v129(const pi5_mouse_wire_v129_t *p,
 uint32_t *last,pi5_mouse_event_v129_t *out)
{
 if(!p || !last || !out)return -1;
 if(p->bytes[0]!=PI5_U129_MOUSE_MAGIC_0 ||
    p->bytes[1]!=PI5_U129_MOUSE_MAGIC_1)return 0;
 __atomic_thread_fence(__ATOMIC_ACQUIRE);
 if(p->bytes[2]!=1u || p->bytes[3]!=0u)return -2;
 const uint32_t seq=get32(p);
 if(!seq || (int32_t)(seq-*last)<=0)return 0;
 uint8_t b[5];
 for(unsigned i=0;i<5u;i++)b[i]=p->bytes[8u+i];
 uint8_t check=0xa5u;
 for(unsigned i=2;i<=7;i++)check=(uint8_t)(check^p->bytes[i]);
 for(unsigned i=0;i<4;i++)check=(uint8_t)(check^b[i]);
 __atomic_thread_fence(__ATOMIC_ACQUIRE);
 if(p->bytes[0]!=PI5_U129_MOUSE_MAGIC_0 ||
    p->bytes[1]!=PI5_U129_MOUSE_MAGIC_1 ||
    get32(p)!=seq)return 0; /* torn transfer; try next tick */
 if(b[4]!=check || (b[0]&~7u))return -3;
 out->sequence=seq;
 out->buttons=b[0];out->dx=(int8_t)b[1];
 out->dy=(int8_t)b[2];out->wheel=(int8_t)b[3];
 *last=seq;
 return 1;
}
