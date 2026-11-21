#include "pi5_hal.h"
pi5_hal_status_t pi5_hal_query(pi5_hal_capabilities_t *cap)
{
    if (!cap) return PI5_HAL_BAD_ARGUMENT;
    *cap = (pi5_hal_capabilities_t){
        .abi_version = FRF_PI5_HAL_ABI_VERSION,
        .bcm2712_ready = 0u, .uart_ready = 0u, .timer_ready = 0u,
        .framebuffer_ready = 0u, .block_io_ready = 0u, .usb_ready = 0u,
        .audio_ready = 0u, .multicore_ready = 0u
    };
    return PI5_HAL_OK;
}
pi5_hal_status_t pi5_hal_boot_init(void) { return PI5_HAL_NOT_IMPLEMENTED; }
pi5_hal_status_t pi5_hal_video_init(uint32_t w, uint32_t h)
{
    if (!w || !h) return PI5_HAL_BAD_ARGUMENT;
    return PI5_HAL_NOT_IMPLEMENTED;
}
pi5_hal_status_t pi5_hal_block_init(void) { return PI5_HAL_NOT_IMPLEMENTED; }
pi5_hal_status_t pi5_hal_usb_init(void) { return PI5_HAL_NOT_IMPLEMENTED; }
pi5_hal_status_t pi5_hal_audio_init(void) { return PI5_HAL_NOT_IMPLEMENTED; }
