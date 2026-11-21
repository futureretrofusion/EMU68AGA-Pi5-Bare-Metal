/* SPDX-License-Identifier: MIT
 * Pure native-host tests of Pi5 JIT MMU alias/epoch contract.
 */
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "../jit_address.h"

int pi5_jit_sync_aliases(const void *w, const void *x, size_t n)
{
    (void)w; (void)x; (void)n; return 0;
}
int main(void)
{
    pi5_jit_region_t r={0};
    void *out=(void *)(uintptr_t)123u;
    assert(pi5_jit_resolve_executable(&r, (void *)(uintptr_t)0x10000000u,
           4u, 1u, &out) == PI5_JIT_MAP_NOT_READY);
    assert(!out);
    assert(pi5_jit_region_init(&r, 0x10000000u, 0x1000000000ULL,
           8192u, 4096u, 77u) == PI5_JIT_MAP_OK);
    assert(pi5_jit_resolve_executable(&r, (void *)(uintptr_t)0x10000120u,
           16u, 77u, &out) == PI5_JIT_MAP_OK);
    assert((uintptr_t)out == 0x1000000120ULL);
    assert(pi5_jit_resolve_executable(&r, (void *)(uintptr_t)0x10001fffu,
           4u, 77u, &out) == PI5_JIT_MAP_INVALID && !out);
    assert(pi5_jit_resolve_executable(&r, (void *)(uintptr_t)0x10000120u,
           4u, 78u, &out) == PI5_JIT_MAP_STALE && !out);
    assert(pi5_jit_region_init(&r, 0x10000001u, 0x1000000000ULL,
           4096u, 4096u, 1u) == PI5_JIT_MAP_INVALID);
    assert(pi5_jit_region_init(&r, 0x10000000u, 0x1000000000ULL,
           4096u, 4096u, 0u) == PI5_JIT_MAP_INVALID);
    assert(pi5_jit_region_init(&r, 0x10000000u, UINTPTR_MAX - 4095u,
           8192u, 4096u, 1u) == PI5_JIT_MAP_INVALID);
    puts("PASS: Pi5 JIT alias resolution, range, generation, overflow guards");
    return 0;
}
