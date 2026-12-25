#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "dap_main.h"
#include "usb2uart.h"
#include "settings.h"
#include "console_cmds.h"
#include "target_ctrl.h"
#include "button.h"
#include "status_led.h"
#include "hid_comm.h"
#include "swj_clock.h"
#include "uf2_update.h"

static const char *TAG = "cherrydap";

uint8_t dap_get_firmware_version_string(char *str)
{
    /* DAP_Info allows up to 60 characters */
    strlcpy(str, esp_app_get_description()->version, 60);
    return (uint8_t)(strlen(str) + 1U);
}

void app_main(void)
{
    settings_init();

    /* USB serial number: custom one from NVS, or derived from the chip's factory MAC */
    settings_get_serial(serial_number_dynamic);
    ESP_LOGI(TAG, "firmware %s, serial number %s%s%s", esp_app_get_description()->version, serial_number_dynamic,
             g_settings.nickname[0] ? ", nickname " : "", g_settings.nickname);
    ESP_LOGI(TAG, "pins: SWCLK/TCK=%d SWDIO/TMS=%d TDI=%d TDO=%d nRESET=%d UART TX=%d RX=%d",
             g_settings.pins.swclk_tck, g_settings.pins.swdio_tms, g_settings.pins.tdi,
             g_settings.pins.tdo, g_settings.pins.nreset, g_settings.pins.uart_tx, g_settings.pins.uart_rx);
    ESP_LOGI(TAG, "optional pins (-1 = unused): nTRST=%d power=%d SWDIO dir=%d button=%d LED=%d",
             g_settings.pins.ntrst, g_settings.pins.power, g_settings.pins.swdio_dir,
             g_settings.pins.button, g_settings.pins.led);

    if (uf2_update_was_rolled_back()) {
        ESP_LOGW(TAG, "the last firmware update did not start, running the previous version");
    }

    status_led_init();

    uf2_reason_t update_reason = uf2_update_take_request();
    if (update_reason != UF2_REASON_NONE) {
        button_init(true);
        uf2_update_run(update_reason); /* does not return */
    }

    target_ctrl_init();
    swj_clock_init(); /* before chry_dap_init(), which sets the default clock */

    /* chry_dap_init() sets up the USB<->UART ring buffers used by the UART RX task */
    chry_dap_init(0, ESP_USBD_BASE);
    uartx_preinit();
    button_init(false);
    console_cmds_start();

    /* Task watchdog: the chip resets if the DAP loop stops running for
     * CONFIG_ESP_TASK_WDT_TIMEOUT_S seconds (e.g. stuck in a driver call). */
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    int64_t last_wdt_feed = 0;
    while (1) {
        chry_dap_handle();
        chry_dap_usb2uart_handle();
        /* button, console and HID requests run here, between DAP commands */
        target_ctrl_handle();
        hid_comm_handle();
        uf2_update_handle();
        status_led_handle();

        /* feed the watchdog every 100 ms, not on every pass of this hot loop */
        int64_t now = esp_timer_get_time();
        if (now - last_wdt_feed > 100 * 1000) {
            last_wdt_feed = now;
            esp_task_wdt_reset();
        }
    }
}
