/* SPDX-License-Identifier: MIT
 * FRF Pi 5 AArch64 JIT cache coherency API.
 * Memory mapping and cross-core quiescence are responsibilities of caller.
 */
#ifndef FRF_PI5_JIT_SYNC_H
#define FRF_PI5_JIT_SYNC_H
#include <stddef.h>
/* Distinct virtual addresses for the SAME physical code bytes:
 * writer: writable normal-memory mapping; executable: executable mapping.
 * Both must have equal 4-KiB page offsets.
 * Returns 0 on success, -1 bad/overflowing range, -2 alias mismatch.
 */
int pi5_jit_sync_aliases(const void *writer, const void *executable, size_t length);
/* For W->X mprotect on the same VA, or direct write/execute mapping. */
int pi5_jit_sync_code(void *start, size_t length);
#endif
