/* SPDX-License-Identifier: MIT
 * FRF Pi5 executable alias resolver for Emu68 JIT blocks.
 */
#ifndef FRF_PI5_JIT_ADDRESS_H
#define FRF_PI5_JIT_ADDRESS_H
#include <stdint.h>
#include <stddef.h>

enum pi5_jit_map_result {
    PI5_JIT_MAP_OK = 0,
    PI5_JIT_MAP_NOT_READY = -1,
    PI5_JIT_MAP_INVALID = -2,
    PI5_JIT_MAP_STALE = -3,
    PI5_JIT_MAP_SYNC_FAILED = -4
};
typedef struct pi5_jit_region {
    uintptr_t write_base;
    uintptr_t exec_base;
    size_t bytes;
    uint32_t page_size;
    uint32_t generation;
} pi5_jit_region_t;

/* No mappings are created here; caller supplies validated and owned MMU VAs.
 * generation must change whenever the JIT MMU mapping is replaced.
 */
int pi5_jit_region_init(pi5_jit_region_t *region, uintptr_t write_base,
                        uintptr_t exec_base, size_t bytes,
                        uint32_t page_size, uint32_t generation);

int pi5_jit_resolve_executable(const pi5_jit_region_t *region,
                               const void *writer, size_t length,
                               uint32_t expected_generation,
                               void **executable_out);

/* Resolve then synchronize code bytes, without assuming Emu68's hardcoded
 * OR 0x1000000000 execution alias. Does not invalidate 68K source blocks.
 */
int pi5_jit_publish_code(const pi5_jit_region_t *region,
                         const void *writer, size_t length,
                         uint32_t expected_generation,
                         void **executable_out);
#endif
