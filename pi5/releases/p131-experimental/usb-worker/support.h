/* Little-endian USB worker: the few names the Pi 3 / H6 gamepad files expect. */
#ifndef USB127_SUPPORT_H
#define USB127_SUPPORT_H
#include <stdint.h>
#include <stddef.h>
void *memset(void *d,int c,size_t n);
void *memcpy(void *d,const void *s,size_t n);
#endif
