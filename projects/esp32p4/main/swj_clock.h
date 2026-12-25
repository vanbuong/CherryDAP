#pragma once
/*
 * SWD/JTAG clock generation.
 *
 * DAP.c derives its delay from the compile-time constants CPU_CLOCK, IO_PORT_WRITE_CYCLES and
 * DELAY_SLOW_CYCLES. The real numbers depend on the CPU frequency, the GPIO bus latency and the
 * compiler, so measure them once at boot and override DAP.c's weak Set_Clock_Delay().
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t cpu_hz;
    uint32_t fast_period;    /* CPU cycles of one SWCLK period without delay (fast_clock = 1) */
    uint32_t slow_period;    /* CPU cycles of one SWCLK period with clock_delay = 1 */
    uint32_t delay_step_x16; /* additional CPU cycles per clock_delay step, times 16 */
} swj_clock_cal_t;

typedef struct {
    bool fast;      /* DAP_Data.fast_clock */
    uint32_t delay; /* DAP_Data.clock_delay */
} swj_clock_cfg_t;

/* Fastest configuration that does not exceed the requested clock [Hz] */
swj_clock_cfg_t swj_clock_calc(const swj_clock_cal_t *cal, uint32_t clock);

/* Measure the timing; call once before chry_dap_init(), while the DAP pins are not driven yet */
void swj_clock_init(void);

/* Highest SWCLK/TCK frequency [Hz] the pin functions can generate */
uint32_t swj_clock_max(void);

#ifdef __cplusplus
}
#endif
