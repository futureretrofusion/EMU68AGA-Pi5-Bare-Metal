/* SPDX-License-Identifier: MIT
 * EMU68AGA Pi5 v1.30: physical RP1 USB mouse producer (Circle LE/core0)
 * -> original Emu68 AGA bridge consumer (BE/core1).
 *
 * The mailbox is a dedicated 4KB physical SRAM-like DRAM page at PA
 * 0x02600000, disjoint from physical Amiga Chip RAM 0x02000000,
 * expansion Slow RAM 0x02400000, AGA heap 0x02800000,
 * the firmware ROM initrd at 0x01000000 and both JIT images.
 * It is not mapped into the 68K guest address space.
 *
 * v130 is an EXPERIMENTAL hybrid-loader hardware candidate.
 * A SPSC byte-indexed ring intentionally avoids 16/32-bit endian
 * shared atomic state. Producer/consumer run on distinct A76 cores.
 *
 * Ring is initially invalid: producer clears slots and writes magic
 * before secondary Emu core starts. No synthetic USB reports.
 */
#ifndef FRF_PI5_USB_RING_V130_H
#define FRF_PI5_USB_RING_V130_H
#include <stdint.h>
#include <stddef.h>
#define PI5_USB_RING_PA UINT64_C(0x02600000)
#define PI5_USB_RING_PAGE_SIZE 4096u
#define PI5_USB_RING_CAPACITY 128u
#define PI5_USB_RING_OFFSET 64u
#define PI5_USB_RING_STRIDE 8u
#define PI5_USB_RING_MAX_CONSUME 32u
typedef struct {
    volatile uint8_t b[PI5_USB_RING_PAGE_SIZE];
} pi5_usb_ring_v130_t;
typedef struct {
    uint8_t buttons;
    int8_t dx,dy,wheel;
    uint8_t seq;
} pi5_usb_mouse_v130_t;
static inline void pi5_usb_ring_barrier_v130(void) {
#if defined(__aarch64__)
    __asm__ volatile("dmb ish":::"memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}
static inline uint8_t pi5_usb_ring_checksum_v130(
    uint8_t buttons,uint8_t dx,uint8_t dy,uint8_t wheel,uint8_t seq) {
    return (uint8_t)(0xa7u^buttons^dx^dy^wheel^seq);
}
static inline int pi5_usb_ring_ready_v130(
    const volatile pi5_usb_ring_v130_t *r) {
    return r && r->b[2]=='F' && r->b[3]=='R' &&
           r->b[4]=='M' && r->b[5]=='5' &&
           r->b[6]==1u && r->b[7]==0u;
}
static inline void pi5_usb_ring_init_v130(volatile pi5_usb_ring_v130_t *r) {
    if(!r)return;
    for(unsigned i=0;i<PI5_USB_RING_PAGE_SIZE;i++)r->b[i]=0;
    pi5_usb_ring_barrier_v130();
    r->b[2]='F';r->b[3]='R';r->b[4]='M';r->b[5]='5';
    r->b[6]=1;r->b[7]=0;
    pi5_usb_ring_barrier_v130();
}
/* Return 1 inserted, 0 full, -1 invalid. The caller must supply a
 * physical Circle mouse event; no timer-based or test-mode synthesis. */
static inline int pi5_usb_ring_publish_v130(
    volatile pi5_usb_ring_v130_t *r,uint8_t buttons,
    int8_t dx,int8_t dy,int8_t wheel) {
    if(!pi5_usb_ring_ready_v130(r) || (buttons&~7u))return -1;
    uint8_t head=(uint8_t)(r->b[0]&127u);
    uint8_t tail=(uint8_t)(r->b[1]&127u);
    uint8_t next=(uint8_t)((head+1u)&127u);
    if(next==tail){r->b[11]++;return 0;}
    const uint8_t seq=(uint8_t)(r->b[8]+1u);
    volatile uint8_t *slot=&r->b[PI5_USB_RING_OFFSET+
                                   ((uint32_t)head*PI5_USB_RING_STRIDE)];
    slot[0]=buttons;slot[1]=(uint8_t)dx;slot[2]=(uint8_t)dy;
    slot[3]=(uint8_t)wheel;slot[4]=seq;
    slot[5]=pi5_usb_ring_checksum_v130(
                   buttons,(uint8_t)dx,(uint8_t)dy,(uint8_t)wheel,seq);
    slot[6]=0;slot[7]=0;
    pi5_usb_ring_barrier_v130();
    r->b[8]=seq;
    r->b[0]=next;
    return 1;
}
/* Return 1 real report, 0 empty, -1 broken/checksum. Each dequeued
 * physical event is delivered to the existing 68K quadrature bridge.
 * The consumer never invents movement/buttons. */
static inline int pi5_usb_ring_take_v130(
    volatile pi5_usb_ring_v130_t *r,pi5_usb_mouse_v130_t *e) {
    if(!pi5_usb_ring_ready_v130(r) || !e)return -1;
    uint8_t tail=(uint8_t)(r->b[1]&127u);
    pi5_usb_ring_barrier_v130();
    if(tail==(r->b[0]&127u))return 0;
    volatile uint8_t *slot=&r->b[PI5_USB_RING_OFFSET+
                                   ((uint32_t)tail*PI5_USB_RING_STRIDE)];
    const uint8_t b=slot[0],dx=slot[1],dy=slot[2],wheel=slot[3];
    const uint8_t seq=slot[4],sum=slot[5];
    pi5_usb_ring_barrier_v130();
    if((b&~7u) || sum!=pi5_usb_ring_checksum_v130(b,dx,dy,wheel,seq)) {
        r->b[10]++; /* do not stall forever on one bad packet */
        r->b[1]=(uint8_t)((tail+1u)&127u);
        return -1;
    }
    e->buttons=b;e->dx=(int8_t)dx;e->dy=(int8_t)dy;
    e->wheel=(int8_t)wheel;e->seq=seq;
    r->b[1]=(uint8_t)((tail+1u)&127u);
    return 1;
}
#endif
