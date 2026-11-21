#include "uart.h"
#include <stdint.h>

/*
 * BCM2712 debug-header PL011 (ttyAMA10), NOT RP1 UART0 on the GPIO header.
 * 0x107d001000 from Raspberry Pi earlycon documentation.
 * Assume the firmware has configured its clock and baud rate.
 */
#define PI5_DBG_UART_BASE UINT64_C(0x107d001000)
#define PL011_DR  UINT64_C(0x00)
#define PL011_FR  UINT64_C(0x18)
#define PL011_FR_TXFF (1u << 5)
#define PI5_UART_SPIN_LIMIT 1000000u

static volatile uint32_t *reg32(uint64_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(PI5_DBG_UART_BASE + offset);
}

int pi5_uart_putc(char ch)
{
    volatile uint32_t *const fr = reg32(PL011_FR);
    volatile uint32_t *const dr = reg32(PL011_DR);
    unsigned spins = PI5_UART_SPIN_LIMIT;
    while ((*fr & PL011_FR_TXFF) != 0u && spins != 0u) --spins;
    if (spins == 0u) return 0;
    *dr = (uint32_t)(unsigned char)ch;
    return 1;
}

void pi5_uart_write(const char *s)
{
    if (!s) return;
    while (*s) {
        if (*s == '\n' && !pi5_uart_putc('\r')) return;
        if (!pi5_uart_putc(*s++)) return;
    }
}

void pi5_uart_hex64(uint64_t n)
{
    static const char hd[] = "0123456789ABCDEF";
    pi5_uart_write("0x");
    for (int shift = 60; shift >= 0; shift -= 4)
        if (!pi5_uart_putc(hd[(n >> (unsigned)shift) & 15u])) return;
}
