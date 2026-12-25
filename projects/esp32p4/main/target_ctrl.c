#include <stdatomic.h>
#include "target_ctrl.h"
#include "settings.h"
#include "DAP_config.h"
#include "DAP.h"
#include "swd_host.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "soc/lp_system_reg.h"
#include "soc/soc.h"

static const char *TAG = "target";

#define NRST_PULSE_US (50 * 1000)  /* same pulse length as HSLink-Pro */
#define POR_OFF_US    (200 * 1000) /* long enough for a load switch output to discharge */

/* Use the CMSIS-Core definition if available. */
#if !defined(SCB_AIRCR_PRIGROUP_Msk)
#define SCB_AIRCR_PRIGROUP_Msk (7UL << 8U)
#endif

volatile uint8_t g_dap_nreset_hold; /* see DAP_config.h */

static atomic_uint_fast8_t s_reset_request; /* bit set of reset_method_t, 0 = none */
static bool s_power_on;
static int64_t s_nrst_release_at;    /* 0 = no pulse in progress */
static int64_t s_power_restore_at;   /* 0 = no power cycle in progress */

bool target_has_power_pin(void)
{
    return g_settings.pins.power != PIN_NONE;
}

static void apply_power(bool on)
{
    if (target_has_power_pin()) {
        gpio_write(g_settings.pins.power, on ? 1U : 0U);
    }
}

void target_ctrl_init(void)
{
    s_power_on = g_settings.power_on;
    if (target_has_power_pin()) {
        dap_gpio_setup(g_settings.pins.power);
        apply_power(s_power_on);
        gpio_set_mode(g_settings.pins.power, GPIO_OUTPUT_MODE);
        ESP_LOGI(TAG, "target power on GPIO%d: %s", g_settings.pins.power, s_power_on ? "on" : "off");
    }
}

void target_set_power(bool on)
{
    s_power_on = on;
    s_power_restore_at = 0;
    apply_power(on);
}

bool target_get_power(void)
{
    return s_power_on;
}

void target_request_reset(uint8_t mask)
{
    atomic_fetch_or(&s_reset_request, mask ? mask : g_settings.reset_mask);
}

/* SYSRESETREQ through the Cortex-M AIRCR register; only possible while the port is in SWD mode */
static bool software_reset(void)
{
    if (DAP_Data.debug_port != DAP_PORT_SWD) {
        ESP_LOGW(TAG, "arm_swd_soft reset needs an active SWD connection");
        return false;
    }
    uint32_t val;
    uint8_t ok = swd_read_word(NVIC_AIRCR, &val);
    ok = ok && swd_write_word(NVIC_AIRCR, VECTKEY | (val & SCB_AIRCR_PRIGROUP_Msk) | SYSRESETREQ);
    if (!ok) {
        ESP_LOGW(TAG, "arm_swd_soft reset: SWD access failed");
    }
    return ok;
}

void target_ctrl_handle(void)
{
    int64_t now = esp_timer_get_time();

    if (s_nrst_release_at && now >= s_nrst_release_at) {
        s_nrst_release_at = 0;
        dap_nreset_release();
    }
    if (s_power_restore_at && now >= s_power_restore_at) {
        s_power_restore_at = 0;
        apply_power(s_power_on);
    }

    uint8_t req = atomic_exchange(&s_reset_request, 0);
    if (req == 0) {
        return;
    }

    if (req & (1U << RESET_NRST)) {
        ESP_LOGI(TAG, "reset: nRESET pulse");
        dap_nreset_assert();
        s_nrst_release_at = now + NRST_PULSE_US;
    }
    if (req & (1U << RESET_ARM_SWD_SOFT)) {
        ESP_LOGI(TAG, "reset: SYSRESETREQ over SWD");
        software_reset();
    }
    if (req & (1U << RESET_POR)) {
        if (!target_has_power_pin()) {
            ESP_LOGW(TAG, "por reset needs the power pin (config set power <gpio>)");
        } else if (s_power_on) {
            ESP_LOGI(TAG, "reset: power cycle");
            apply_power(false);
            s_power_restore_at = now + POR_OFF_US;
        }
    }
}

void system_enter_download_mode(void)
{
    ESP_LOGW(TAG, "rebooting into ROM download mode");
    apply_power(false);
    REG_SET_BIT(LP_SYSTEM_REG_SYS_CTRL_REG, LP_SYSTEM_REG_FORCE_DOWNLOAD_BOOT);
    esp_restart();
}
