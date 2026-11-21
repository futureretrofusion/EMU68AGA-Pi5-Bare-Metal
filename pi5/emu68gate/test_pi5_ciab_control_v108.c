/* Full actual donor AGA 1.119 floppy + 8520 DDRB test, native host */
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include "pi5_ciab_control_v108.h"
#include "pi5_cia_disk_status_v107.h"
#include "pi5_aga_probe_v106.h"
static unsigned pass,fail;
#define TEST(x) do {if(x)pass++;else {fail++;printf("FAIL line %d %s\n",__LINE__,#x);}}while(0)
int main(void) {
    uint8_t *chip=calloc(1,2097152u), *adf=calloc(1,901120u);
    if(!chip || !adf)return 2;
    pi5_aga119_t a={0};
    TEST(pi5_aga119_init(&a,chip,2097152u,0,0)==0);
    TEST(pi5_aga119_insert_adf(&a,0,adf,901120u,1)==0);
    pi5_cia_v61_t cia;pi5_cia_v61_reset(&cia);
    pi5_ciab_control_v108_t cb={0};cb.effective=0xffu;
    pi5_cia_disk_status_v107_t ds={0};
    uint8_t shadow[0x400]={0};
    uint32_t packed=0,words=0;
    /* Latch a select+motor-on before setting direction outputs.
     * A REAL CIA leaves all input pins high until DDRB is enabled. */
    TEST(pi5_ciab_control_v108_write(&cb,&cia,&a,1u,0x77u));
    TEST(a.ciab_prb==0xffu);
    pi5_aga_disk_probe_v106(a.core,&packed,&words);
    TEST((packed&0x00ffffffu)==0xff0000u);
    TEST(pi5_cia_disk_refresh_v107(&ds,&a,&cia,shadow)==0xffu);
    /* Now enabling DDRB is what actually selects the disk/motor. */
    TEST(pi5_ciab_control_v108_write(&cb,&cia,&a,3u,0xffu));
    TEST(a.ciab_prb==0x77u);
    pi5_aga_disk_probe_v106(a.core,&packed,&words);
    TEST((packed&0x00ff0000u)==0u); /* selected drive0 */
    TEST((packed&0x0000ff00u)==0x100u); /* motor latched ON */
    TEST((pi5_cia_disk_refresh_v107(&ds,&a,&cia,shadow)&0x20u)==0u);
    TEST((shadow[1]&0x10u)==0u); /* track 0 */
    TEST((shadow[1]&0x08u)==0u); /* write protected */
    /* Changing DDRB to zero must deselect, but motor keeps running. */
    TEST(pi5_ciab_control_v108_write(&cb,&cia,&a,3u,0u));
    TEST(a.ciab_prb==0xffu);
    pi5_aga_disk_probe_v106(a.core,&packed,&words);
    TEST((packed&0x00ff0000u)==0x00ff0000u);
    TEST((packed&0x0000ff00u)==0x100u);
    /* A new PRB latch with input direction still has NO output. */
    TEST(pi5_ciab_control_v108_write(&cb,&cia,&a,1u,0x7fu));
    TEST(a.ciab_prb==0xffu);
    /* Direct DDRB activation then selects again without false motor edge. */
    TEST(pi5_ciab_control_v108_write(&cb,&cia,&a,3u,0xffu));
    TEST(a.ciab_prb==0x7fu);
    TEST(cb.ddrb==0xffu && cb.prb_latch==0x7fu && cb.effective==0x7fu);
    TEST(cb.prb_writes==2u && cb.ddrb_writes==3u && cb.writes==5u);
    TEST((cb.event[0]&0xffffu)==0xff00u); /* effective FF and DDR0 */
    TEST((cb.event[1]&0xffffu)==0x77ffu); /* effective 77 with DDR FF */
    TEST(pi5_ciab_control_v108_write(&cb,&cia,&a,0u,0xffu));
    TEST(cb.writes==5u); /* port-A does not drive floppy */
    /* The actual MFM floppy must still rotate after it was deselected:
     * Kickstart regularly deselects while setting up Paula DMA. */
    pi5_ciab_control_v108_write(&cb,&cia,&a,3u,0u); /* deselect */
    pi5_aga_disk_probe_v106(a.core,&packed,&words);
    TEST((packed&0x0000ff00u)==0x100u); /* motor remains on */
    pi5_aga119_custom_write(&a,0xdff096u,2,0x8210u);
    pi5_aga119_custom_write(&a,0xdff020u,2,0u);
    pi5_aga119_custom_write(&a,0xdff022u,2,0x1000u);
    pi5_aga119_custom_write(&a,0xdff024u,2,0x8008u);
    pi5_aga119_custom_write(&a,0xdff024u,2,0x8008u);
    for(unsigned i=0;i<32;i++)pi5_aga119_run_line(&a);
    TEST((chip[0x1000u]||chip[0x1001u]));
    TEST((pi5_aga119_custom_read(&a,0xdff01eu,2)&0x0002u)!=0u);
    pi5_aga_disk_probe_v106(a.core,&packed,&words);
    TEST(words==0u && (packed&0xffu)==0u);
    printf("Pi5 CIA-B DDRB/MTR real donor integration: %u PASS %u FAIL\n",pass,fail);
    pi5_aga119_t unused={0};(void)unused;
    free(chip);free(adf);
    return !!fail;
}
