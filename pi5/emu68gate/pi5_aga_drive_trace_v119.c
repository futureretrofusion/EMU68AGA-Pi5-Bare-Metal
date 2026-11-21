/* Original AGA119 drive snapshot with full private C layout isolated
 * to one Pi5 adapter. No mutation of guest or peripheral state. */
#include "../chipset122/core/src/internal.h"
#include "pi5_aga_drive_trace_v109.h"
uint32_t pi5_aga_drive_trace_v109(const aga_t *a,uint8_t ciaa_pin) {
    uint32_t f=0u,cyl=0u,prb=255u;
    if(a && a->dsk) {
        const disk_t *d=a->dsk;
        const disk_drive_t *drive=&d->drv[0];
        f|=(uint32_t)!!drive->inserted;
        f|=(uint32_t)!!drive->motor<<1u;
        f|=(uint32_t)!!drive->changed<<2u;
        f|=(uint32_t)!!drive->wprot<<3u;
        f|=(uint32_t)(drive->cyl==0)<<4u;
        f|=(uint32_t)(d->selected==0)<<5u;
        cyl=(uint32_t)drive->cyl;
        prb=(uint32_t)d->prb;
    }
    return ((uint32_t)ciaa_pin<<24u) | (f<<16u) |
           ((cyl&255u)<<8u) | (prb&255u);
}
