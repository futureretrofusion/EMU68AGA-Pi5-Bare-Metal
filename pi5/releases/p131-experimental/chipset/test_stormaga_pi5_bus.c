/* Real StormAGA chipset and USB mouse adapter regression.
 * Links the existing unmodified AGA-STORM chipset122 C sources. */
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#include "stormaga_pi5_bus.h"
#include "../chipset122/core/src/internal.h"
static void check(int ok,const char *msg){
    if(!ok){fprintf(stderr,"FAIL: %s\n",msg);exit(1);}
}
int main(void){
    frf_stormaga_pi5_bus_t b={0};
    uint8_t *chip=(uint8_t*)calloc(1,2u*1024u*1024u);
    check(chip!=0,"chip allocation");
    check(frf_stormaga_pi5_init(&b,chip,2097152u,0,0)==0,
          "real AGA init (PAL)");
    uint32_t v=0;
    check(frf_stormaga_pi5_write(&b,0x102u,4u,0x12345678u),"chip write");
    check(chip[0x102u]==0x12 && chip[0x103u]==0x34 &&
          chip[0x104u]==0x56 && chip[0x105u]==0x78,
          "guest big endian chip memory");
    check(frf_stormaga_pi5_read(&b,0x102u,4u,&v) && v==0x12345678u,
          "chip 32 read");
    check(frf_stormaga_pi5_read(&b,0x103u,2u,&v) && v==0x3456u,
          "unaligned byte-pair read");
    check(frf_stormaga_pi5_write(&b,0x00dff072u,4u,0x12345678u),
          "AGA real 32-bit blitter register bus");
    check(b.chipset.core->blt.bdat==0x1234u &&
          b.chipset.core->blt.adat==0x5678u,
          "OGA blitter word split");
    check(frf_stormaga_pi5_write(&b,0x00bfd100u,1u,0x4du),
          "CIA B disk control");
    check(b.chipset.ciab_prb==0x4du,"CIA B source state");
    check(frf_stormaga_pi5_read(&b,0x00bfd100u,1u,&v) && v==0x4du,
          "CIA B read");
    /* No silent fake CIA-A timer implementation. */
    check(!frf_stormaga_pi5_read(&b,0x00bfe401u,1u,&v),
          "unimplemented CIA timer must remain unhandled");
    check(!frf_stormaga_pi5_read(&b,0x01000000u,4u,&v),
          "Fast RAM is CPU/MMU-owned, not fabricated by chipset");
    check(!frf_stormaga_pi5_write(&b,0x1ffffeu,4u,0x1234u),
          "Chip boundary crossing denied");
    const uint8_t report[3]={0x03u,0x05u,0xfdu};
    check(frf_stormaga_pi5_usb_mouse(&b,report,3u),
          "real USB mouse report delivered");
    check(pi5_aga119_mouse_joy0dat(&b.chipset)==0xfd05u,
          "mouse quadrature (JOY0DAT)");
    check(frf_stormaga_pi5_read(&b,0x00dff00au,2u,&v) &&
          v==0xfd05u,"JOYO custom mouse visible to CPU");
    check(!frf_stormaga_pi5_usb_mouse(&b,report,2u),
          "reject malformed USB mouse packet");
    const uint32_t previous_frames=b.chipset.frames;
    frf_stormaga_pi5_run_frame(&b);
    check(b.chipset.frames>previous_frames,"AGA lines/frame progressed");
    check(b.chip_reads==2 && b.chip_writes==1 &&
          b.custom_reads==1 && b.custom_writes==1 &&
          b.cia_reads==1 && b.cia_writes==1 && b.mouse_packets==1,
          "bridge operation counters");
    printf("PASS: real AGA custom/BLT/CIA/2MiB chip/MOUSE HID/frame bus adapter; previous frames=%u new=%u\n",
           previous_frames,b.chipset.frames);
    aga_destroy(b.chipset.core);
    free(chip);
    return 0;
}
