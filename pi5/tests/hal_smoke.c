#include "pi5_hal.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    pi5_hal_capabilities_t cap;
    assert(pi5_hal_query(0) == PI5_HAL_BAD_ARGUMENT);
    assert(pi5_hal_query(&cap) == PI5_HAL_OK);
    assert(cap.abi_version == FRF_PI5_HAL_ABI_VERSION);
    assert(!cap.bcm2712_ready && !cap.uart_ready && !cap.timer_ready);
    assert(!cap.framebuffer_ready && !cap.block_io_ready);
    assert(!cap.usb_ready && !cap.audio_ready && !cap.multicore_ready);
    assert(pi5_hal_boot_init() == PI5_HAL_NOT_IMPLEMENTED);
    assert(pi5_hal_video_init(0u, 480u) == PI5_HAL_BAD_ARGUMENT);
    assert(pi5_hal_video_init(640u, 480u) == PI5_HAL_NOT_IMPLEMENTED);
    assert(pi5_hal_block_init() == PI5_HAL_NOT_IMPLEMENTED);
    assert(pi5_hal_usb_init() == PI5_HAL_NOT_IMPLEMENTED);
    assert(pi5_hal_audio_init() == PI5_HAL_NOT_IMPLEMENTED);
    puts("PASS: Pi5 HAL scaffold correctly reports unfinished hardware");
    return 0;
}
