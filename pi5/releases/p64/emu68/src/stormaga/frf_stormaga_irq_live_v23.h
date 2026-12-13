/* P23: CPU0 chooses the authoritative, post-ACK virtual AGA IPL.
 * Asynchronous ARM/PPC requests retain their pre-existing priority.
 * Original non-StormAGA Emu68 ProcessIRQ logic remains unchanged. */
#ifndef FRF_STORMAGA_IRQ_LIVE_V23_H
#define FRF_STORMAGA_IRQ_LIVE_V23_H
static inline unsigned frf_stormaga_irq_choose_v23(
     unsigned prior_arm_or_ppc_level, unsigned resolved_aga_ipl) {
    if(resolved_aga_ipl>7u)resolved_aga_ipl=7u;
    return prior_arm_or_ppc_level>resolved_aga_ipl?
           prior_arm_or_ppc_level:resolved_aga_ipl;
}
#endif
