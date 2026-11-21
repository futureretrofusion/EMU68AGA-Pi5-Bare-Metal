#include "uart.h"
#include <stdint.h>

/* First stage: no heap, interrupts, graphics, filesystem, or Emu68 calls. */
__attribute__((noreturn))
void pi5_diag_main(uint64_t firmware_dtb)
{
    uint64_t mpidr = 0, current_el = 0;
    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(mpidr));
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(current_el));

    pi5_uart_write("\nFRF Emu68AGA Pi5 -- ARM64 early boot diagnostic v0.2\n");
    pi5_uart_write("Platform target: BCM2712, debug-header PL011 (firmware baud)\n");
    pi5_uart_write("MPIDR_EL1="); pi5_uart_hex64(mpidr); pi5_uart_write("\n");
    pi5_uart_write("CurrentEL="); pi5_uart_hex64(current_el); pi5_uart_write("\n");
    pi5_uart_write("DTB pointer="); pi5_uart_hex64(firmware_dtb); pi5_uart_write("\n");
    pi5_uart_write("HAL: no AGA/JIT/storage/USB/video drivers enabled\n");
    pi5_uart_write("PI5 DIAGNOSTIC END -- waiting for hardware bringup\n");
    for (;;) __asm__ volatile("wfe" ::: "memory");
}
