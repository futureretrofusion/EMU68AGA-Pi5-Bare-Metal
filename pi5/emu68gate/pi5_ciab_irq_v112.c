/* Pi5 genuine CIA-B timer source, GPL-2.0-only. */
#include "pi5_ciab_irq_v112.h"
void pi5_ciab_irq_v112_reset(pi5_ciab_irq_v112_t *q) {
 if(!q)return;
 *q=(pi5_ciab_irq_v112_t){0};
 pi5_cia_timers_v98_reset(&q->timers);
}
void pi5_ciab_irq_v112_sync(pi5_ciab_irq_v112_t *q,uint64_t now,uint64_t frq){
 if(q)pi5_cia_timers_v98_sync(&q->timers,now,frq);
}
void pi5_ciab_irq_v112_hsync(pi5_ciab_irq_v112_t *q){
 if(!q)return;
 q->lines++;
 pi5_cia_timers_v98_frames(&q->timers,q->lines);
}
void pi5_ciab_irq_v112_write(pi5_ciab_irq_v112_t *q,unsigned reg,uint8_t value){
 if(q)pi5_cia_timers_v98_write(&q->timers,reg,value);
}
uint8_t pi5_ciab_irq_v112_peek(const pi5_ciab_irq_v112_t *q,unsigned reg){
 return q?pi5_cia_timers_v98_peek(&q->timers,reg):0xffu;
}
int pi5_ciab_irq_v112_poll(pi5_ciab_irq_v112_t *q){
 return q?pi5_cia_irq_v106_poll(&q->events,&q->timers):0;
}
