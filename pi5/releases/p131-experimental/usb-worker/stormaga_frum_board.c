/* SPDX-License-Identifier: GPL-2.0-or-later
 * P127: the Pi 4 "FRUM" Zorro II board (6D73/69) for usbmass.device, here in the reserved RAM next to the USB
 * worker, which serves it directly. Layout and identity as in the Pi 4's frf_usb_mass_board.c. */
#include <stdint.h>
#include <boards.h>
#include <mmu.h>
#include <A64.h>
#include <support.h>
#include "frf_usb_mass.h"
#define FRUM_PA UINT64_C(0x02780000)
#define FRUM_VA UINT64_C(0xF2F10000)
#define AC_NIB(n)   ((uint16_t)(((n)&15u)<<12))
#define AC_BYTE(b)  AC_NIB((b)>>4), AC_NIB(b)
#define AC_INV(b)   AC_NIB((~(b))>>4), AC_NIB(~(b))
static const uint16_t um_rom[32]={
    AC_BYTE(0xC1), AC_INV(0x69), AC_INV(0x00), AC_INV(0x00), AC_INV(0x6d), AC_INV(0x73),
    AC_INV(0x55), AC_INV(0x53), AC_INV(0x42), AC_INV(0x4d), AC_INV(0x00), AC_INV(0x00),
    AC_INV(0x00), AC_INV(0x00), AC_INV(0x00), AC_INV(0x00)
};
static void frum_map(struct ExpansionBoard *board)
{
    mmu_map(FRUM_PA,FRUM_VA,FRF_UM_BOARD_BYTES,MMU_ACCESS|MMU_ISHARE|MMU_ATTR_UNCACHED,0);
    mmu_map(FRUM_PA,board->map_base,FRF_UM_BOARD_BYTES,MMU_ACCESS|MMU_ISHARE|MMU_ALLOW_EL0|MMU_ATTR_UNCACHED,0);
    __asm__ volatile("dsb sy; isb":::"memory");
    volatile uint32_t *w=(volatile uint32_t*)(uintptr_t)FRUM_VA;
    for(unsigned i=0;i<FRF_UM_BOARD_BYTES/4u;i++)w[i]=0;
    volatile struct frf_um_shared *s=(volatile struct frf_um_shared*)w;
    s->version=FRF_UM_VERSION; s->bytes=sizeof(struct frf_um_shared); s->sector_size=FRF_UM_SECTOR_SIZE; s->state=FRF_UM_IDLE;
    __asm__ volatile("dsb sy":::"memory"); s->magic=FRF_UM_MAGIC;     /* last: the worker starts on it */
    kprintf("[P127 USBMASS] Z2 board at 0x%08x\n",board->map_base);
}
static struct ExpansionBoard frum_board={ um_rom,FRF_UM_BOARD_BYTES,0,0,1,frum_map };
static void * __attribute__((used,section(".boards.z2"))) frum_board_ref=&frum_board;
