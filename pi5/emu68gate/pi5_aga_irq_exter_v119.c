/* Original AGA119 Paula level6 EXTER interrupt delivery. */
#include "../chipset122/core/src/internal.h"
#include "pi5_aga_irq_exter_v112.h"
#include "aga/regs.h"
void pi5_aga_irq_raise_exter_v112(aga_t *a){
 if(a)aga_intreq_set(a,INTF_EXTER);
}
