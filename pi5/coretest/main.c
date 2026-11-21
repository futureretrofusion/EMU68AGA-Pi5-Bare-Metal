#include "aga/chipset.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    const uint32_t bytes = 2u * 1024u * 1024u;
    uint8_t *ram = (uint8_t *)calloc(bytes, 1u);
    assert(ram != NULL);
    aga_config_t cfg = {0};
    cfg.blit_immediate = 1;
    cfg.render = 1;
    aga_t *a = aga_create(ram, bytes, &cfg);
    assert(a != NULL);
    assert(aga_lines_per_frame(a) >= 300);
    assert(aga_get_vpos(a) == 0);
    assert(aga_framebuffer(a) != NULL);
    aga_run_frame(a);
    assert(aga_frame_count(a) >= 1);
    assert(aga_get_ipl(a) >= 0);
    assert(aga_get_ipl(a) <= 7);
    aga_set_ntsc(a, 1);
    aga_reset(a);
    assert(aga_is_ntsc(a) != 0);
    assert(aga_lines_per_frame(a) >= 260);
    aga_run_frame(a);
    assert(aga_frame_count(a) >= 1);
    aga_set_brightness(a, 150);
    uint8_t lut[256];
    assert(aga_tone_build(lut, 150, 0));
    assert(lut[0] == 0);
    assert(lut[255] == 255);
    assert(!aga_disk_inserted(a, 0));

    /* Exercise the virtual floppy API without claiming to boot an ADF. */
    const uint32_t adf_size = 901120u;
    uint8_t *adf = (uint8_t *)calloc(adf_size, 1u);
    assert(adf != NULL);
    assert(aga_disk_insert(a, 0, adf, 512u, 1) == -2);
    assert(aga_disk_insert(a, 0, adf, adf_size, 1) == 0);
    assert(aga_disk_inserted(a, 0));
    aga_disk_eject(a, 0);
    assert(!aga_disk_inserted(a, 0));
    free(adf);

    aga_destroy(a);
    free(ram);
    puts("PASS: AGA 1.119 host PAL/NTSC/frame/tone/ADF API smoke");
    return 0;
}
