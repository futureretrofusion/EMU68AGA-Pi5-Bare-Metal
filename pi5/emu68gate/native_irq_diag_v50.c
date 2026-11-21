/* Pi5-only temporary diagnostics until the Pi3 agastat sink is ported.
 * This does not simulate IRQs; the real Emu68 loop handles ctx->INTF.AGA.
 */
#include <stdint.h>
volatile uint32_t pi5_irq_observed;
volatile uint32_t pi5_irq_last_pc;
void aga_diag_irq(int level,int from_virtual) {
    pi5_irq_observed=((unsigned)(from_virtual!=0)<<8)|((unsigned)level&7u);
}
void aga_diag_pc_sample(uint32_t pc) { pi5_irq_last_pc=pc; }
