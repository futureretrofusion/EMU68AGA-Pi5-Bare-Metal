#ifndef FRF_PI5_HAL_H
#define FRF_PI5_HAL_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define FRF_PI5_HAL_ABI_VERSION 1u
typedef enum {
    PI5_HAL_OK = 0,
    PI5_HAL_NOT_IMPLEMENTED = -1,
    PI5_HAL_BAD_ARGUMENT = -2,
    PI5_HAL_HARDWARE_ERROR = -3
} pi5_hal_status_t;
typedef struct {
    uint32_t abi_version;
    uint32_t bcm2712_ready;
    uint32_t uart_ready;
    uint32_t timer_ready;
    uint32_t framebuffer_ready;
    uint32_t block_io_ready;
    uint32_t usb_ready;
    uint32_t audio_ready;
    uint32_t multicore_ready;
} pi5_hal_capabilities_t;
pi5_hal_status_t pi5_hal_query(pi5_hal_capabilities_t *cap);
pi5_hal_status_t pi5_hal_boot_init(void);
pi5_hal_status_t pi5_hal_video_init(uint32_t width, uint32_t height);
pi5_hal_status_t pi5_hal_block_init(void);
pi5_hal_status_t pi5_hal_usb_init(void);
pi5_hal_status_t pi5_hal_audio_init(void);
#ifdef __cplusplus
}
#endif
#endif
