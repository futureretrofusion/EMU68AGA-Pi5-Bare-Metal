/* SPDX-License-Identifier: MIT
 * QEMU AArch64 BE test for Emu68's real A64 encoder and JIT cache coherency.
 * Tests W->X and dual VA aliases. NOT actual 68K instruction execution.
 */
#include <stdint.h>
#include <stddef.h>
#include "A64.h"
#include "jit_sync.h"
#include "jit_address.h"

static long sys6(long n, long a, long b, long c, long d, long e, long f)
{
    register long x0 asm("x0") = a;
    register long x1 asm("x1") = b;
    register long x2 asm("x2") = c;
    register long x3 asm("x3") = d;
    register long x4 asm("x4") = e;
    register long x5 asm("x5") = f;
    register long x8 asm("x8") = n;
    __asm__ volatile("svc #0" : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
                     : "memory", "cc");
    return x0;
}
static void message(const char *s, size_t n)
{
    (void)sys6(64, 1, (long)(uintptr_t)s, (long)n, 0, 0, 0);
}
#define SAY(s) message(s, sizeof(s) - 1u)
#define MAP_ANON_PRIVATE (0x02L | 0x20L)
#define MAP_SHARED 1L
#define PROT_RW 3L
#define PROT_RX 5L
#define PAGE_BYTES 4096L
static int bad_mapping(long p) { return p < 0 && p >= -4095; }
static void fill_code(uint32_t *code, unsigned n)
{
    code[0] = mov_immed_u16(0, (uint16_t)n, 0);
    code[1] = add_immed(0, 0, 2);
    code[2] = bx_lr();
}
int pi5_jit_test_main(void)
{
    long map = sys6(222, 0, PAGE_BYTES, PROT_RW, MAP_ANON_PRIVATE, -1, 0);
    if (bad_mapping(map)) { SAY("FAIL: mmap\n"); return 1; }
    uint32_t *code = (uint32_t *)(uintptr_t)map;
    fill_code(code, 40);
    if (pi5_jit_sync_code(code, 12) != 0) { SAY("FAIL: flush\n"); return 2; }
    if (sys6(226, map, PAGE_BYTES, PROT_RX, 0, 0, 0)) { SAY("FAIL: RX\n"); return 3; }
    int (*fn)(void) = (int (*)(void))(uintptr_t)map;
    if (fn() != 42) { SAY("FAIL: generated code\n"); return 4; }
    if (sys6(226, map, PAGE_BYTES, PROT_RW, 0, 0, 0)) { SAY("FAIL: RW\n"); return 5; }
    fill_code(code, 98);
    if (pi5_jit_sync_code(code, 12) != 0) { SAY("FAIL: reflush\n"); return 6; }
    if (sys6(226, map, PAGE_BYTES, PROT_RX, 0, 0, 0)) { SAY("FAIL: second RX\n"); return 7; }
    if (fn() != 100) { SAY("FAIL: stale executable\n"); return 8; }

    if (pi5_jit_sync_code((void *)(uintptr_t)(~(uintptr_t)3), 16) == 0) {
        SAY("FAIL: wrap accepted\n"); return 9;
    }
    if (pi5_jit_sync_code(NULL, 0) != 0) { SAY("FAIL: zero length\n"); return 10; }
    (void)sys6(215, map, PAGE_BYTES, 0, 0, 0, 0);

    /* Linux memfd creates shared physical pages mapped at TWO different VAs:
     * RW writer and RX code. Pi5 MMU backend will eventually provide these.
     */
    static const char name[] = "frf-pi5-jit";
    long fd = sys6(279, (long)(uintptr_t)name, 0, 0, 0, 0, 0);
    if (bad_mapping(fd)) { SAY("FAIL: memfd_create\n"); return 11; }
    if (sys6(46, fd, PAGE_BYTES, 0, 0, 0, 0)) { SAY("FAIL: ftruncate\n"); return 12; }
    long write_alias = sys6(222, 0, PAGE_BYTES, PROT_RW, MAP_SHARED, fd, 0);
    long exec_alias = sys6(222, 0, PAGE_BYTES, PROT_RX, MAP_SHARED, fd, 0);
    if (bad_mapping(write_alias) || bad_mapping(exec_alias) || write_alias == exec_alias) {
        SAY("FAIL: dual MMU aliases\n"); return 13;
    }
    uint32_t *wc = (uint32_t *)(uintptr_t)write_alias;
    int (*xf)(void) = (int (*)(void))(uintptr_t)exec_alias;
    pi5_jit_region_t region = {0};
    void *translated_exec = 0;
    if (pi5_jit_region_init(&region, (uintptr_t)write_alias,
                            (uintptr_t)exec_alias, PAGE_BYTES, 4096u, 33u)) {
        SAY("FAIL: map registration\n"); return 14;
    }
    fill_code(wc, 75);
    if (pi5_jit_publish_code(&region, wc, 12, 33u, &translated_exec) != 0 ||
        translated_exec != (void *)(uintptr_t)exec_alias) {
        SAY("FAIL: dual-cache publication\n"); return 15;
    }
    if (xf() != 77) { SAY("FAIL: execute RX alias\n"); return 16; }
    fill_code(wc, 200);
    region.generation = 34u; /* Simulate replacement and reject stale caller. */
    if (pi5_jit_publish_code(&region, wc, 12, 33u, &translated_exec)
            != PI5_JIT_MAP_STALE || translated_exec != NULL) {
        SAY("FAIL: stale mapping accepted\n"); return 17;
    }
    if (pi5_jit_publish_code(&region, wc, 12, 34u, &translated_exec) != 0 ||
        translated_exec != (void *)(uintptr_t)exec_alias) {
        SAY("FAIL: dual-alias re-publication\n"); return 18;
    }
    if (xf() != 202) { SAY("FAIL: stale dual alias\n"); return 19; }
    if (pi5_jit_sync_aliases(wc, (void *)(uintptr_t)(exec_alias+1), 12) != -2) {
        SAY("FAIL: alias alignment guard\n"); return 18;
    }
    (void)sys6(215, write_alias, PAGE_BYTES, 0, 0, 0, 0);
    (void)sys6(215, exec_alias, PAGE_BYTES, 0, 0, 0, 0);
    (void)sys6(57, fd, 0, 0, 0, 0, 0);
    SAY("PASS: BE A64 code generation, W^X and dual-alias JIT cache sync\n");
    return 0;
}
