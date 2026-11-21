#ifndef FRF_PI5_EARLY_UART_H
#define FRF_PI5_EARLY_UART_H
#include <stdint.h>
int pi5_uart_putc(char ch);
void pi5_uart_write(const char *s);
void pi5_uart_hex64(uint64_t value);
#endif
