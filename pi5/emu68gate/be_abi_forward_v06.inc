/* Production Emu68 entry ABI: from LE bridge input
 *  x0=BE entry, x1=BE report, x2=ROM_PA, w3=ROM length
 * to BE Emu68 AAPCS: x0=report, x1=ROM_PA, w2=length.
 * Preserve x11 as the function target. Used unchanged by the QEMU ABI
 * regression, so a future mismatch fails *before* another SD install.
 */
.macro PI5_FORWARD_EMU68_ARGS
    mov x11,x0
    mov x0,x1
    mov x1,x2
    mov w2,w3
.endm
