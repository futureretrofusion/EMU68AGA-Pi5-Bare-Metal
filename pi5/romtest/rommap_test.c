/* SPDX-License-Identifier: MIT
 * Host and ARM64 cross-compile smoke for Pi5 68K ROM mapping.
 * Synthetic ROM fixtures only. No copyrighted ROM embedded in source.
 */
#include "rommap.h"
#include <stdio.h>
#include <stdint.h>
#include <assert.h>
#include <string.h>

static uint8_t data[PI5_ROM_1M];

static void set_header(uint8_t *ptr,uint32_t entry) {
    ptr[0]=0x11u;ptr[1]=0x14u;
    ptr[2]=0x4eu;ptr[3]=0xf9u;
    ptr[4]=(uint8_t)(entry>>24);
    ptr[5]=(uint8_t)(entry>>16);
    ptr[6]=(uint8_t)(entry>>8);
    ptr[7]=(uint8_t)entry;
}
int main(void) {
    pi5_rommap_t map={0};
    uint8_t byte=0;
    uint16_t word=0;
    uint32_t longword=0,entry=0,header=0;
    assert(pi5_rommap_init(&map,data,0u)==-1);
    assert(pi5_rommap_init(&map,data,PI5_ROM_1M)==-2);
    set_header(data,0x00f80002u);
    assert(pi5_rommap_init(&map,data,PI5_ROM_1M)==-2);
    set_header(data+PI5_ROM_512K,0x00f800d2u);
    assert(pi5_rommap_init(&map,data,PI5_ROM_1M)==0);
    assert(map.f8_offset==PI5_ROM_512K);
    assert(pi5_rommap_reset_header(&map,&header,&entry)==0);
    assert(header==0x11144ef9u);
    assert(entry==0x00f800d2u);
    assert(pi5_rommap_read32(&map,0x00f80004u,&longword)==0);
    assert(longword==entry);
    assert(pi5_rommap_read32(&map,0x00000004u,&longword)==0);
    assert(longword==entry);
    assert(pi5_rommap_read16(&map,0x00e00000u,&word)==0);
    assert(word==0x1114u);
    assert(pi5_rommap_read16(&map,0x00f80000u,&word)==0);
    assert(word==0x1114u);
    data[PI5_ROM_512K-1u]=0xa5;
    data[PI5_ROM_1M-1u]=0x5a;
    assert(pi5_rommap_read8(&map,0x00e7ffffu,&byte)==0 && byte==0xa5);
    assert(pi5_rommap_read8(&map,0x00ffffffu,&byte)==0 && byte==0x5a);
    assert(pi5_rommap_read8(&map,0x00e80000u,&byte)==-2);
    assert(pi5_rommap_read8(&map,0x00f00000u,&byte)==-2);
    assert(pi5_rommap_read8(&map,0x01000000u,&byte)==-2);
    assert(pi5_rommap_read16(&map,0x00f80001u,&word)==-1);
    assert(pi5_rommap_read32(&map,0x00f80001u,&longword)==-1);
    pi5_rommap_set_overlay(&map,0);
    assert(pi5_rommap_read32(&map,0x00000004u,&longword)==-2);
    assert(pi5_rommap_read32(&map,0x00f80004u,&longword)==0);
    assert(longword==entry);
    pi5_rommap_set_overlay(&map,1);
    assert(pi5_rommap_read32(&map,0x00000004u,&longword)==0);
    memset(data,0,sizeof(data));
    set_header(data,0x00f800d2u);
    assert(pi5_rommap_init(&map,data,PI5_ROM_512K)==0);
    assert(map.f8_offset==0u);
    assert(pi5_rommap_read32(&map,0u,&longword)==0);
    assert(longword==0x11144ef9u);
    assert(pi5_rommap_read8(&map,0x00e00000u,&byte)==-2);
    puts("PASS: Pi5 ROM E0+F8 bank order, guest A24 decoding, reset overlay, BE reads, boundary rejection");
    puts("NOTE: ROM mapping is host-only; no physical Pi5 Kickstart execution or SD reads");
    return 0;
}
