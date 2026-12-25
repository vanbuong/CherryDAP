#include "swj_clock.h"
#include "DAP_config.h"
#include "DAP.h"
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

static const char *TAG = "swj_clock";

#define MEASURE_BITS  64U
#define MEASURE_RUNS  8U
#define MEASURE_DELAY 33U /* second point of the delay line, 32 steps above clock_delay = 1 */

static swj_clock_cal_t s_cal;

/* Same pin sequence as SW_WRITE_BIT() in SW_DP.c */
#define MEASURE_FUNC(name, pin_delay)                          \
    static uint32_t IRAM_ATTR __attribute__((noinline)) name(uint32_t delay) \
    {                                                          \
        (void)delay;                                           \
        uint32_t start = esp_cpu_get_cycle_count();            \
        for (uint32_t i = 0; i < MEASURE_BITS; i++) {          \
            PIN_SWDIO_OUT(i);                                  \
            PIN_SWCLK_TCK_CLR();                               \
            pin_delay;                                         \
            PIN_SWCLK_TCK_SET();                               \
            pin_delay;                                         \
        }                                                      \
        return esp_cpu_get_cycle_count() - start;              \
    }

MEASURE_FUNC(measure_fast, PIN_DELAY_FAST())
MEASURE_FUNC(measure_slow, PIN_DELAY_SLOW(delay))

/* An interrupt can only make a run longer, so the shortest run is the undisturbed one */
static uint32_t shortest(uint32_t (*func)(uint32_t), uint32_t delay)
{
    uint32_t best = UINT32_MAX;
    for (uint32_t i = 0; i < MEASURE_RUNS; i++) {
        uint32_t cycles = func(delay);
        if (cycles < best) {
            best = cycles;
        }
    }
    return best;
}

void swj_clock_init(void)
{
    /* The DAP pins are still inputs here: this only toggles their output registers */
    uint32_t fast = shortest(measure_fast, 0);
    uint32_t slow = shortest(measure_slow, 1);
    uint32_t slower = shortest(measure_slow, MEASURE_DELAY);

    s_cal.cpu_hz = esp_rom_get_cpu_ticks_per_us() * 1000000U;
    s_cal.fast_period = fast / MEASURE_BITS;
    s_cal.slow_period = slow / MEASURE_BITS;
    s_cal.delay_step_x16 = (slower - slow) * 16U / (MEASURE_BITS * (MEASURE_DELAY - 1U));

    ESP_LOGI(TAG, "max SWCLK/TCK %lu kHz (CPU cycles per period: fast %lu, slow %lu, delay step %lu/16)",
             (unsigned long)(swj_clock_max() / 1000U), (unsigned long)s_cal.fast_period,
             (unsigned long)s_cal.slow_period, (unsigned long)s_cal.delay_step_x16);
}

uint32_t swj_clock_max(void)
{
    return s_cal.fast_period ? s_cal.cpu_hz / s_cal.fast_period : 0;
}

/* Overrides the weak function in DAP.c; called for DAP_SWJ_Clock and from DAP_Setup() */
void Set_Clock_Delay(uint32_t clock)
{
    swj_clock_cfg_t cfg = swj_clock_calc(&s_cal, clock);
    DAP_Data.fast_clock = cfg.fast ? 1U : 0U;
    DAP_Data.clock_delay = cfg.delay;
}
