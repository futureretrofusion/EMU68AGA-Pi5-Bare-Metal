/* Pi5 LE AArch64 no-libc adapter for FRF native Pi4 xHCI transport.
   Drop console printing on CPU1: core0 owns UART/HDMI.
   All xHCI diagnostics are in shared status registers. */
#ifndef FRF_PI5_NATIVE_SUPPORT_H
#define FRF_PI5_NATIVE_SUPPORT_H
#include <stdint.h>
#include <stddef.h>
#define LE32(x) ((uint32_t)(x))
#define LE64(x) ((uint64_t)(x))
#define LE16(x) ((uint16_t)(x))
#define BE32(x) __builtin_bswap32((uint32_t)(x))
#define BE16(x) __builtin_bswap16((uint16_t)(x))
#define BE64(x) __builtin_bswap64((uint64_t)(x))
#define dsb() __asm__ volatile("dsb sy" ::: "memory")
#define kprintf(...) ((void)0)
#endif
