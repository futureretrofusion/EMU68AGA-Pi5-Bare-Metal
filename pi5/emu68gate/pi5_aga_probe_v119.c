/* Pi5-only original AGA core adapter, no synthetic IRQ sources. */
#include "../chipset122/core/src/internal.h"
#include "pi5_aga_probe_v106.h"
#include "aga/regs.h"
void pi5_aga_irq_raise_ports_v106(aga_t *core) {
    if(core)aga_intreq_set(core,INTF_PORTS);
}
void pi5_aga_disk_probe_v106(const aga_t *core,uint32_t *packed,uint32_t *left) {
    if(packed)*packed=0u;
    if(left)*left=0u;
    if(!core || !core->dsk)return;
    const disk_t *disk=core->dsk;
    const uint32_t result=((uint32_t)(disk->drv[0].inserted!=0)<<24) |
        ((uint32_t)(disk->selected&255)<<16) |
        ((uint32_t)(disk->drv[0].motor!=0)<<8) |
        (uint32_t)(disk->dma_active!=0);
    if(packed)*packed=result;
    if(left)*left=(uint32_t)disk->dma_left;
}
