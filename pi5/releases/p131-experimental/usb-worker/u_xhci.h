/* SPDX-License-Identifier: GPL-2.0-only
 * xHCI transport for the Pi 5's two RP1 controllers. Grown from the H6 build's h6_xhci.c. */
#ifndef U_XHCI_H
#define U_XHCI_H
#include <stdint.h>
#define XC 2u                       /* controllers */
#define XSLOTS 32u
#define XEPS 40u                    /* endpoints per controller besides EP0 */
#define XBUF 1024u
enum { SP_FS=1,SP_LS,SP_HS,SP_SS,SP_SSP };
typedef struct { uint32_t route; uint8_t speed,rport,tts,ttp,hub,nports,ttt; } xslot_t;
extern uint64_t u_dma_cpu,u_dma_bus;                         /* RP1 sees RAM at cpu-u_dma_cpu+u_dma_bus */
extern void u_pump(void);                                    /* called while waiting: input keeps flowing */
uint64_t u_now(void); uint64_t u_hz(void); void u_ms(unsigned n); void u_us(unsigned n);
int      xhc_start(unsigned c,uintptr_t base);               /* reset and run: 0, <0 = why not */
int      xhc_live(unsigned c);
int      xhc_dead(unsigned c);                               /* halted, system or controller error */
unsigned xhc_ports(unsigned c);
int      xhc_is_usb3(unsigned c,unsigned p);
uint32_t xhc_portsc(unsigned c,unsigned p);
void     xhc_port_ack(unsigned c,unsigned p,uint32_t v);     /* clear the change bits seen in v */
int      xhc_port_reset(unsigned c,unsigned p,int warm);     /* speed id, <0 = failed */
int      xhc_slot_new(unsigned c,const xslot_t *s,int unaddressed);
void     xhc_slot_free(unsigned c,unsigned slot);
int      xhc_slot_hub(unsigned c,unsigned slot,unsigned nports,unsigned ttt);
unsigned xhc_address(unsigned c,unsigned slot);
int      xhc_mps0(unsigned c,unsigned slot,unsigned mps);
int      xhc_ctl(unsigned c,unsigned slot,uint8_t rt,uint8_t rq,uint16_t val,uint16_t idx,uint16_t len,void *data,unsigned ms);
int      xhc_ep_open(unsigned c,unsigned slot,unsigned addr,unsigned attr,unsigned mps,unsigned ival,unsigned burst); /* handle */
int      xhc_ep_fix(int h);                                  /* after an error or a timeout: ready for the next transfer */
void     xhc_poll(void);                                     /* collect events of all controllers */
int      xhc_busy(int h);
int      xhc_xfer(int h,void *buf,unsigned len);             /* one bulk/interrupt transfer, up to 64 KB, not crossing 64 KB */
int      xhc_result(int h,unsigned *got);                    /* 0 = still running, else completion code */
uint8_t *xhc_buf(int h);
int      xhc_in(int h,uint8_t *d,unsigned max);              /* interrupt/bulk IN with its own buffer: re-arms itself */
int      xhc_failed(int h);                                  /* that endpoint stopped on an error: xhc_in_fix */
void     xhc_in_fix(int h);
extern volatile uint32_t xhc_stat_cc[XC],xhc_stat_bad[XC];
#endif
