#include "swj_clock.h"

swj_clock_cfg_t swj_clock_calc(const swj_clock_cal_t *cal, uint32_t clock)
{
    swj_clock_cfg_t cfg = { .fast = false, .delay = 1 };

    if (clock == 0) {
        clock = 1;
    }
    /* round up: a longer period is slower than requested, never faster */
    uint32_t period = (cal->cpu_hz + (clock - 1U)) / clock;

    if (period <= cal->fast_period) {
        cfg.fast = true;
    } else if (period > cal->slow_period && cal->delay_step_x16 != 0) {
        uint64_t extra_x16 = (uint64_t)(period - cal->slow_period) * 16U;
        cfg.delay = 1U + (uint32_t)((extra_x16 + (cal->delay_step_x16 - 1U)) / cal->delay_step_x16);
    }
    return cfg;
}
