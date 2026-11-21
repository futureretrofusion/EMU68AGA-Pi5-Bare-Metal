/* SPDX-License-Identifier: MIT
 * Pi5-only optional firmware HDMI framebuffer debug console.
 * Requires a preconfigured HDMI scanout from firmware; no promise on
 * firmware revisions. Does not touch Pi3/Pi4 display hardware.
 */
#ifndef FRF_PI5_HW_HDMI_H
#define FRF_PI5_HW_HDMI_H
#include <stdint.h>
#include <stddef.h>
struct pi5_hdmi_fb {
    uintptr_t phys;
    uint32_t size, width, height, pitch, depth, order;
    uint32_t cursor_row;
    uint8_t enabled;
};
/* Calls the BCM2712 property mailbox before MMU is on. Return 0 on
 * success; any failure leaves the serial diagnostic usable.
 */
int pi5_hdmi_init(void);
const struct pi5_hdmi_fb *pi5_hdmi_state(void);
void pi5_hdmi_line(const char *message);
/* Pre-MMU / post-MMU visual checkpoint with a giant single digit in the
 * header itself, so progress is visible even if text-log rendering stalls.
 * 0: screen init; 1: main entered; 2: early logs; 3: EL1 entered;
 * 4: MMU tables built; 5: framebuffer pages mapped; 6: MMU switching;
 * 7: MMU returned; 8: JIT first run; 9: JIT patched/finished.
 */
void pi5_hdmi_stage(unsigned stage);
void pi5_hdmi_failed(void);

void pi5_hdmi_hex(const char *label,uint64_t value);
void pi5_hdmi_fill(uint8_t r,uint8_t g,uint8_t b);
/* Test-only: renders pixels to ordinary memory, without mailbox calls. */
#ifdef PI5_TEST_CONSOLE
int pi5_hdmi_attach_test(void *base,uint32_t width,uint32_t height,
                         uint32_t pitch,uint32_t depth);
#endif
#endif
