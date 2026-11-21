/* SPDX-License-Identifier: MIT
 * FRF EMU68 Pi5 bounded persistent log, FAT32 volume layout / file validator.
 * No FAT/MBR/FSINFO/directory edits; only a preallocated 8.3 file's
 * proven contiguous data sectors can be written.
 *
 * This library is platform-independent. Pi5 SDHCI access is a separate
 * block-device adapter that must be physically verified before deployment.
 */
#ifndef FRF_FATLOG_H
#define FRF_FATLOG_H
#include <stdint.h>
#include <stddef.h>
enum { FRF_SECTOR=512u, FRF_LOG_SECTORS=2048u };
typedef int (*frf_read_fn)(void*, uint32_t, uint8_t[512]);
typedef int (*frf_write_fn)(void*, uint32_t, const uint8_t[512]);
typedef struct {
    void *device;
    frf_read_fn read;
    frf_write_fn write;
    uint32_t volume_serial;
    uint32_t part_start, part_size, file_start;
    uint32_t next_slot, next_seq, written;
    uint32_t last_error;
    uint8_t armed;
    uint8_t scratch[512];
} FrfFatLog;

enum {
 FRF_LOG_OK=0, FRF_LOG_IO=1, FRF_LOG_NO_MBR=2, FRF_LOG_NO_FAT32=3,
 FRF_LOG_NOT_FOUND=4, FRF_LOG_FRAGMENTED=5, FRF_LOG_SIGNATURE=6,
 FRF_LOG_NO_WRITE=7, FRF_LOG_BAD_RECORD=8, FRF_LOG_SAFETY=9,
 FRF_LOG_TOO_SMALL=10
};
/* Exactly 2048 x 512 bytes file named FRFTRACE.BIN, preallocated by host.
 * Signature first sector is never written. Entire rest is bounded journal.
 * serial must be the 4-byte volume ID read from FAT32 VBR offset 67.
 * expected_start: partition start LBA from known card, not UUID alone.
 */
int frf_fatlog_open(FrfFatLog*, void*, frf_read_fn, frf_write_fn,
                    uint32_t expected_serial, uint32_t expected_start);
int frf_fatlog_record(FrfFatLog*, uint32_t build, uint32_t code,
                      uint32_t guest_pc, uint32_t insns,
                      uint32_t a7, uint32_t isp,
                      uint32_t slice, uint32_t flags);
uint32_t frf_fatlog_crc(const uint8_t*, size_t);
#endif
