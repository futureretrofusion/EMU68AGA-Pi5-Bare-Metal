/* SPDX-License-Identifier: GPL-2.0-only
 * Pi5 platform adapter around ORIGINAL PiStormAGA 1.119 core.
 * Original portable AGA core lives in ../../core/src and is NOT copied
 * or forked. This adapter is single-threaded; caller owns the lock.
 * CIA timers/keyboard require a future Pi5 service: CIA-A and CIA-B
 * disk control pins are implemented by the original donor's disk API.
 */
#ifndef FRF_PI5_AGA119_BRIDGE_H
#define FRF_PI5_AGA119_BRIDGE_H
#include <stdint.h>
#include "aga/chipset.h"
#include "mouse.h"
typedef struct pi5_aga119 {
    aga_t *core;
    uint8_t *chipram;
    uint32_t chip_bytes;
    volatile int ipl;
    /* P24 coherent line-start timestamp and beam snapshot, published
     * once per actual AGA line on CPU2, read lock-free on CPU0. */
    uint32_t beam_seq_v24;
    uint32_t beam_word_v24;
    uint64_t beam_started_v24;
    uint32_t beam_clocks_v24;
    uint32_t beam_freq_v24;
    uint32_t beam_reads_v24;
    uint32_t beam_misses_v24;
    volatile uint32_t frames;
    volatile uint64_t elapsed_cck;
    volatile uint32_t ext_reads;
    volatile uint32_t ext_writes;
    /* CIA-B real register passthrough does not exist on standalone Pi5.
     * Save only the virtual DFx drive-control lines from donor core here.
     */
    uint8_t ciab_prb;
    volatile uint32_t unsupported_mmio;
    pi5_mouse_t mouse;
} pi5_aga119_t;

int pi5_aga119_init(pi5_aga119_t *bridge,uint8_t *chipram,
                    uint32_t chip_bytes,int ntsc,int render);
/* Host-testable arithmetic and coherent snapshot: never moves the beam.
 * 50Hz and native Emu68 JIT speed are unchanged. */
void pi5_aga119_beam_publish_v24(pi5_aga119_t *bridge,
        uint64_t start_tick,uint32_t tick_freq);
int pi5_aga119_beam_read_at_v24(pi5_aga119_t *bridge,uint32_t addr,
        int size,uint64_t now_tick,uint32_t *value);
uint32_t pi5_aga119_custom_read(pi5_aga119_t *bridge,uint32_t addr,int size);
int pi5_aga119_custom_write(pi5_aga119_t *bridge,uint32_t addr,int size,uint32_t value);
void pi5_aga119_run_line(pi5_aga119_t *bridge);
void pi5_aga119_run_frame(pi5_aga119_t *bridge);
int pi5_aga119_insert_adf(pi5_aga119_t *bridge,int drive,
                          const uint8_t *bytes,uint32_t size,int write_protected);
void pi5_aga119_ciab_prb(pi5_aga119_t *bridge,uint8_t value);
int pi5_aga119_ciaa_pra_disk(pi5_aga119_t *bridge,uint8_t *drive_bits);
int pi5_aga119_paula_pull(pi5_aga119_t *bridge,int16_t *out,int frames,int rate);
const uint32_t *pi5_aga119_framebuffer(const pi5_aga119_t *bridge);
/* Return 1 when supported by ORIGINAL 1.119 chipset/disk core.
 * Return 0 for unsupported CIA timers/keyboard to force explicit
 * handling by the future Pi5 CIA driver instead of inventing success.
 * For MMIO read, size=1/2/4 and value is the CPU-observed 68K value.
 */
int pi5_aga119_hid_mouse(pi5_aga119_t *bridge,const uint8_t *report,uint32_t length);
uint16_t pi5_aga119_mouse_joy0dat(const pi5_aga119_t *bridge);
int pi5_aga119_trap_read(pi5_aga119_t *bridge,uint64_t far,int size,uint64_t *value);
int pi5_aga119_trap_write(pi5_aga119_t *bridge,uint64_t far,int size,uint64_t value);
#endif
