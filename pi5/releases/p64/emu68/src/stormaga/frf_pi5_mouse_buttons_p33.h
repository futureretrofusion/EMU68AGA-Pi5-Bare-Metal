/* SPDX-License-Identifier: MIT
 * Pi5 P33 StormAGA physical USB mouse buttons to actual CIA-A PRA pins.
 * Keep the donor 1.119 mouse/POTGOR state and original CIA DDRA/latch.
 */
#ifndef FRF_PI5_MOUSE_BUTTONS_P33_H
#define FRF_PI5_MOUSE_BUTTONS_P33_H
#include "stormaga_cia.h"
#include "stormaga_pi5_bus.h"
static inline void frf_pi5_ciaa_refresh_mouse_p33(
    frf_stormaga_pi5_bus_t *bus,frf_stormaga_cia_t *cia)
{
    if(!bus || !cia)return;
    uint8_t disk=0u;
    uint8_t pins=0xffu;
    if(pi5_aga119_ciaa_pra_disk(&bus->chipset,&disk))
        pins=(uint8_t)(0xc3u|(disk&0x3cu));
    /* PA6 fire is active LOW. Apply before CIA port DDR/latch mux.
     * This way the guest reads correct inputs even with no DF0 media. */
    cia->ports.inputs_a=pi5_mouse_ciaa_pra(&bus->chipset.mouse,pins);
}
#endif
