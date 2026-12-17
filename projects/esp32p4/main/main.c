#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "dap_main.h"
#include "usb2uart.h"
#include "settings.h"
#include "console_cmds.h"

static const char *TAG = "cherrydap";

void app_main(void)
{
    settings_init();

    /* USB serial number: custom one from NVS, or derived from the chip's factory MAC */
    settings_get_serial(serial_number_dynamic);
    ESP_LOGI(TAG, "serial number: %s", serial_number_dynamic);
    ESP_LOGI(TAG, "pins: SWCLK/TCK=%d SWDIO/TMS=%d TDI=%d TDO=%d nRESET=%d UART TX=%d RX=%d",
             g_settings.pins.swclk_tck, g_settings.pins.swdio_tms, g_settings.pins.tdi,
             g_settings.pins.tdo, g_settings.pins.nreset, g_settings.pins.uart_tx, g_settings.pins.uart_rx);

    /* chry_dap_init() sets up the USB<->UART ring buffers used by the UART RX task */
    chry_dap_init(0, ESP_USBD_BASE);
    uartx_preinit();
    console_cmds_start();

    /* Task watchdog: the chip resets if the DAP loop stops running for
     * CONFIG_ESP_TASK_WDT_TIMEOUT_S seconds (e.g. stuck in a driver call). */
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    int64_t last_wdt_feed = 0;
    while (1) {
        chry_dap_handle();
        chry_dap_usb2uart_handle();

        /* feed the watchdog every 100 ms, not on every pass of this hot loop */
        int64_t now = esp_timer_get_time();
        if (now - last_wdt_feed > 100 * 1000) {
            last_wdt_feed = now;
            esp_task_wdt_reset();
        }
    }
}
