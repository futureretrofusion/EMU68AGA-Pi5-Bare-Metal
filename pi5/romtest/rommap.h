/* SPDX-License-Identifier: MIT
 * Pi5-only 68K ROM address decoding; CPU and Kickstart execution are NOT
 * provided here. ROM image bytes remain owned by the caller.
 */
#ifndef PI5_ROMMAP_H
#define PI5_ROMMAP_H
#include <stdint.h>
#include <stddef.h>
enum { PI5_ROM_512K = 512u*1024u, PI5_ROM_1M = 1024u*1024u };
typedef struct pi5_rommap {
    const uint8_t *raw;
    size_t raw_bytes;
    uint32_t f8_offset;  /* offset of $F80000 ROM bank within caller bytes */
    uint8_t overlay;
} pi5_rommap_t;
/* Accepts single 512K Kickstart or ordered E0 512K + F8 512K.
 * A valid layout is not proof that a Kickstart can execute.
 */
int pi5_rommap_init(pi5_rommap_t *out, const uint8_t *data, size_t bytes);
void pi5_rommap_set_overlay(pi5_rommap_t *rom, int overlay);
int pi5_rommap_read8(const pi5_rommap_t *rom, uint32_t guest_addr, uint8_t *out);
int pi5_rommap_read16(const pi5_rommap_t *rom, uint32_t guest_addr, uint16_t *out);
int pi5_rommap_read32(const pi5_rommap_t *rom, uint32_t guest_addr, uint32_t *out);
/* Reads the Amiga reset-overlay ROM ID/JMP longwords. The first longword
 * of common Kickstarts is 0x11144EF9 (ID and JMP instruction), and must
 * not be mistaken for a conventional initialized stack pointer.
 */
int pi5_rommap_reset_header(const pi5_rommap_t *rom,
                            uint32_t *id_and_jump, uint32_t *entry_pc);
/* Returns -1 for invalid arguments/ranges; -2 for unmapped 68K address. */
#endif
