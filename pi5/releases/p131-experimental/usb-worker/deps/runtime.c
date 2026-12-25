/* SPDX-License-Identifier: MIT
 * Freestanding C-memory primitives for the independent Pi 5 diagnostic.
 */
#include <stddef.h>
void *memset(void *dst, int value, size_t length) {
    volatile unsigned char *out=(volatile unsigned char *)dst;
    while(length--) *out++=(unsigned char)value;
    return dst;
}
