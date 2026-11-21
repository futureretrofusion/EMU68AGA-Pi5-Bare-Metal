/* SPDX-License-Identifier: MIT */
#include "jit_address.h"
#include "jit_sync.h"
#include <stdint.h>

/* AArch64 MMU granule selected for the future Pi5 JIT region: 4 KiB.
 * Do NOT confuse this mapping contract with a working BCM2712 page table.
 */
int pi5_jit_region_init(pi5_jit_region_t *r, uintptr_t w, uintptr_t x,
                        size_t n, uint32_t page_size, uint32_t generation)
{
    if (!r) return PI5_JIT_MAP_INVALID;
    *r = (pi5_jit_region_t){0};
    if (!w || !x || !n || generation == 0 ||
        page_size != 4096u || (w & 4095u) || (x & 4095u) ||
        (n & 4095u) || n > UINTPTR_MAX - w || n > UINTPTR_MAX - x)
        return PI5_JIT_MAP_INVALID;
    *r = (pi5_jit_region_t){w, x, n, page_size, generation};
    return PI5_JIT_MAP_OK;
}

int pi5_jit_resolve_executable(const pi5_jit_region_t *r,
                               const void *w, size_t length,
                               uint32_t expected,
                               void **out)
{
    if (out) *out = 0;
    if (!r || !out || !w || length == 0) return PI5_JIT_MAP_INVALID;
    if (!r->write_base || !r->exec_base || !r->bytes || !r->generation)
        return PI5_JIT_MAP_NOT_READY;
    if (r->generation != expected) return PI5_JIT_MAP_STALE;
    uintptr_t addr = (uintptr_t)w;
    if (addr < r->write_base) return PI5_JIT_MAP_INVALID;
    uintptr_t offset = addr - r->write_base;
    if (offset >= r->bytes || length > r->bytes - offset)
        return PI5_JIT_MAP_INVALID;
    uintptr_t x = r->exec_base + offset;
    if (x > UINTPTR_MAX - length) return PI5_JIT_MAP_INVALID;
    *out = (void *)x;
    return PI5_JIT_MAP_OK;
}

int pi5_jit_publish_code(const pi5_jit_region_t *r, const void *w,
                         size_t length, uint32_t expected, void **out)
{
    void *exec = 0;
    int status = pi5_jit_resolve_executable(r, w, length, expected, &exec);
    if (out) *out = 0;
    if (status != 0) return status;
    if (pi5_jit_sync_aliases(w, exec, length) != 0)
        return PI5_JIT_MAP_SYNC_FAILED;
    *out = exec;
    return PI5_JIT_MAP_OK;
}
