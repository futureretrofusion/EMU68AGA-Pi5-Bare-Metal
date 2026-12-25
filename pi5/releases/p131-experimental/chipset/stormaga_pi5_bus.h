/* SPDX-License-Identifier: MIT
 * FRF Pi5 StormAGA virtual 68k bus: adapter, NOT an Emu68 CPU fork.
 * Connects upstream Emu68 hardware bus to the original PiStormAGA core.
 * Unrecognised addresses are reported as unhandled, never mapped to RAM.
 */
#ifndef FRF_STORMAGA_PI5_BUS_H
#define FRF_STORMAGA_PI5_BUS_H
#include <stdint.h>
#include "../chipset119/bridge.h"
typedef struct frf_stormaga_pi5_bus {
    pi5_aga119_t chipset;
    uint8_t *chip_ram;
    uint32_t chip_size;
    uint32_t chip_reads, chip_writes;
    uint32_t custom_reads, custom_writes;
    uint32_t cia_reads, cia_writes;
    uint32_t missing_reads, missing_writes;
    uint32_t mouse_packets;
} frf_stormaga_pi5_bus_t;
/* Caller allocates chip RAM, pins physical backing and owns its lifetime. */
int frf_stormaga_pi5_init(frf_stormaga_pi5_bus_t *bus,
                         uint8_t *chip_ram, uint32_t chip_size,
                         int ntsc, int render);
int frf_stormaga_pi5_read(frf_stormaga_pi5_bus_t *bus,
                         uint32_t guest_addr, unsigned bytes,
                         uint32_t *value);
int frf_stormaga_pi5_write(frf_stormaga_pi5_bus_t *bus,
                          uint32_t guest_addr, unsigned bytes,
                          uint32_t value);
/* USB HID keyboard and joystick require separate CIA/gameport backends.
 * This function only accepts a genuine 3/4-byte boot mouse report. */
int frf_stormaga_pi5_usb_mouse(frf_stormaga_pi5_bus_t *bus,
                              const uint8_t *report, uint32_t len);
void frf_stormaga_pi5_run_line(frf_stormaga_pi5_bus_t *bus);
void frf_stormaga_pi5_run_frame(frf_stormaga_pi5_bus_t *bus);
int frf_stormaga_pi5_ipl(const frf_stormaga_pi5_bus_t *bus);
#endif
