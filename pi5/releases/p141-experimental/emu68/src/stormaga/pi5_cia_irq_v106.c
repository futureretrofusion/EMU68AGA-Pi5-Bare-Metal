/* Pi5 original AGA 1.119 Paula PORTS bridge; GPL-2.0-only */
#include "pi5_cia_irq_v106.h"
int pi5_cia_irq_v106_poll(pi5_cia_irq_v106_t *out,
                          const pi5_cia_timers_v98_t *cia){
  if(!out || !cia)return 0;
  const uint8_t masked=(uint8_t)(__atomic_load_n(&cia->icr_pending,__ATOMIC_ACQUIRE)&__atomic_load_n(&cia->icr_mask,__ATOMIC_ACQUIRE)&0x1fu);
  int event=(masked && !__atomic_load_n(&out->prior_masked_pending,__ATOMIC_ACQUIRE));
  for(unsigned i=0;i<2u;i++){
    if(cia->underflows[i]!=out->last_underflows[i] &&
       (masked & (1u<<i)))event=1;
    out->last_underflows[i]=cia->underflows[i];
  }
  __atomic_store_n(&out->prior_masked_pending,(uint8_t)(masked!=0u),__ATOMIC_RELEASE);
  if(event)out->emitted++;
  return event;
}
