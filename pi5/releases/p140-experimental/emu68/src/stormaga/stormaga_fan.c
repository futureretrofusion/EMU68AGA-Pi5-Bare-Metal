/* SPDX-License-Identifier: MPL-2.0
 * Fan thermal control functions reused from upstream BCM2712 PiStorm.
 * Original 2-second fan curve, original native RP1 PWM and thermal.
 * No PiStorm FPGA or PIO writes.
 */
#include <stdint.h>
#include "support.h"
#include "bcm2712_fan.h"
static uint32_t g_fan_cur_pct   = 0xffffffffu;
static uint32_t g_fan_pwm_range = 2078u;
static int      g_fan_ready     = 0;

static uint32_t bcm2712_fan_curve(int32_t temp_mc, uint32_t min_pct, uint32_t max_pct,
                              int32_t t_min_mc, int32_t t_max_mc) {
    if (temp_mc <= t_min_mc) return min_pct;
    if (temp_mc >= t_max_mc) return max_pct;
    int64_t num = (int64_t)(temp_mc - t_min_mc) * (int64_t)(max_pct - min_pct);
    int64_t den = (int64_t)(t_max_mc - t_min_mc);
    return min_pct + (uint32_t)(num / den);
}

static void bcm2712_fan_apply_pwm(uint32_t pct) {
    if (pct > 100u) pct = 100u;
    if (pct == g_fan_cur_pct) return;
    uint32_t duty = (g_fan_pwm_range * pct) / 100u;
    wr32le((uintptr_t)BCM2712_FAN_PWM1_VA + 0x50ULL, duty);
    wr32le((uintptr_t)BCM2712_FAN_PWM1_VA + 0x00ULL, 0x80000008u); /* SET_UPDATE | CH3_EN */
    g_fan_cur_pct = pct;
}

static uint32_t bcm2712_fan_read_temp_mc(void) {
    uint32_t val = rd32le((uintptr_t)BCM2712_FAN_THERMAL_VA + 0x200ULL);
    if (!(val & (1u << 16))) {
        return 50000u; /* fallback 50.0 C if sensor not valid */
    }
    int32_t code = (int32_t)(val & 0x3ffu);
    int32_t mc   = 450000 - 550 * code;
    return mc > 0 ? (uint32_t)mc : 0u;
}

void stormaga_fan_tick(void) {
    if (!g_fan_ready) return;
    volatile bcm2712_fan_ctrl_t *c = (volatile bcm2712_fan_ctrl_t *)(uintptr_t)BCM2712_FAN_CTRL_VA;
    if (c->magic != BCM2712_FAN_MAGIC) return;

    uint32_t temp_mc = bcm2712_fan_read_temp_mc();
    c->temp_mc = temp_mc;

    uint32_t mode = c->mode;
    uint32_t target;
    if (mode == BCM2712_FAN_MODE_MANUAL) {
        target = c->manual_pct;
        if (target > 100u) target = 100u;
    } else {
        uint32_t min_p = c->min_pct;
        uint32_t max_p = c->max_pct;
        int32_t  tmin  = (int32_t)c->t_min_mc;
        int32_t  tmax  = (int32_t)c->t_max_mc;
        int32_t  hyst  = (int32_t)c->hyst_mc;
        if (min_p > 100u) min_p = 100u;
        if (max_p > 100u) max_p = 100u;
        if (max_p < min_p) max_p = min_p;
        if (tmax <= tmin) tmax = tmin + 10000;
        if (hyst < 0) hyst = 0;

        uint32_t up = bcm2712_fan_curve((int32_t)temp_mc, min_p, max_p, tmin, tmax);
        if (g_fan_cur_pct == 0xffffffffu) {
            target = up;
        } else if (up > g_fan_cur_pct) {
            target = up;
        } else {
            uint32_t dn = bcm2712_fan_curve((int32_t)temp_mc + hyst, min_p, max_p, tmin, tmax);
            target = (dn < g_fan_cur_pct) ? dn : g_fan_cur_pct;
            if (target < min_p) target = min_p;
            if (target > max_p) target = max_p;
        }
    }

    bcm2712_fan_apply_pwm(target);
    c->pwm_pct = g_fan_cur_pct;
    c->ticks   = c->ticks + 1u;
}

void bcm2712_fan_init(uint32_t min_pct) {
    volatile bcm2712_fan_ctrl_t *c = (volatile bcm2712_fan_ctrl_t *)(uintptr_t)BCM2712_FAN_CTRL_VA;
    uint32_t rng = rd32le((uintptr_t)BCM2712_FAN_PWM1_VA + 0x4cULL);
    if (rng == 0u || rng > 65535u) {
        rng = 2078u;
        wr32le((uintptr_t)BCM2712_FAN_PWM1_VA + 0x4cULL, rng);
    }
    g_fan_pwm_range = rng;
    g_fan_cur_pct   = 0xffffffffu;

    if (min_pct > 100u) min_pct = 100u;
    c->magic       = BCM2712_FAN_MAGIC;
    c->version     = BCM2712_FAN_VERSION;
    c->temp_mc     = 0u;
    c->pwm_pct     = 0u;
    c->ticks       = 0u;
    c->pwm_range   = rng;
    c->mode        = BCM2712_FAN_MODE_AUTO;
    c->min_pct     = min_pct;
    c->max_pct     = 100u;
    c->t_min_mc    = 45000u;
    c->t_max_mc    = 72000u;
    c->hyst_mc     = 2000u;
    c->manual_pct  = 50u;
    c->arm_mhz = 0u;
    c->throttle_state = 0u;
    c->led_test_mode = 0u;

    g_fan_ready = 1;
    stormaga_fan_tick();
    kprintf("[FAN] Pi 5 thermal fan controller ready @ 0x%08x: %u.%u C, PWM=%u%% (min=%u%%, range=%u)\n",
            BCM2712_FAN_CTRL_VA, c->temp_mc / 1000u, (c->temp_mc % 1000u) / 100u,
            c->pwm_pct, c->min_pct, rng);
}

