#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "settings.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "settings";
static const char *NVS_NAMESPACE = "cherrydap";

/* Default pin map on header J1 of the ESP32-P4X-Function-EV-Board (see README.md) */
#define DEFAULT_PIN_SWCLK_TCK 21
#define DEFAULT_PIN_SWDIO_TMS 22
#define DEFAULT_PIN_TDI       23
#define DEFAULT_PIN_TDO       6
#define DEFAULT_PIN_nRESET    5
#define DEFAULT_PIN_UART_TX   4
#define DEFAULT_PIN_UART_RX   3

/* UART0 console (log + config commands) on the on-board USB-UART bridge */
#define CONSOLE_UART_TX_PIN 37
#define CONSOLE_UART_RX_PIN 38

dap_settings_t g_settings;

typedef struct {
    const char *key;
    size_t offset;
} pin_key_t;

static const pin_key_t pin_keys[] = {
    { "pin_swclk", offsetof(dap_pins_t, swclk_tck) },
    { "pin_swdio", offsetof(dap_pins_t, swdio_tms) },
    { "pin_tdi", offsetof(dap_pins_t, tdi) },
    { "pin_tdo", offsetof(dap_pins_t, tdo) },
    { "pin_nreset", offsetof(dap_pins_t, nreset) },
    { "pin_uart_tx", offsetof(dap_pins_t, uart_tx) },
    { "pin_uart_rx", offsetof(dap_pins_t, uart_rx) },
};

void settings_set_defaults(dap_settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->pins.swclk_tck = DEFAULT_PIN_SWCLK_TCK;
    s->pins.swdio_tms = DEFAULT_PIN_SWDIO_TMS;
    s->pins.tdi = DEFAULT_PIN_TDI;
    s->pins.tdo = DEFAULT_PIN_TDO;
    s->pins.nreset = DEFAULT_PIN_nRESET;
    s->pins.uart_tx = DEFAULT_PIN_UART_TX;
    s->pins.uart_rx = DEFAULT_PIN_UART_RX;
}

esp_err_t settings_validate_pins(const dap_pins_t *pins, const char **why)
{
    const int8_t *p = (const int8_t *)pins;
    const size_t n = sizeof(dap_pins_t) / sizeof(int8_t);

    for (size_t i = 0; i < n; i++) {
        if (!GPIO_IS_VALID_OUTPUT_GPIO(p[i])) {
            *why = "not a valid output GPIO";
            return ESP_ERR_INVALID_ARG;
        }
        if (p[i] == CONSOLE_UART_TX_PIN || p[i] == CONSOLE_UART_RX_PIN) {
            *why = "GPIO37/38 are used by the UART0 console";
            return ESP_ERR_INVALID_ARG;
        }
        for (size_t j = i + 1; j < n; j++) {
            if (p[i] == p[j]) {
                *why = "the same GPIO is used twice";
                return ESP_ERR_INVALID_ARG;
            }
        }
    }
    return ESP_OK;
}

void settings_get_serial(char *buf)
{
    if (g_settings.serial[0] != '\0') {
        strcpy(buf, g_settings.serial);
        return;
    }

    uint8_t mac[6] = { 0 };
    if (esp_efuse_mac_get_default(mac) != ESP_OK) {
        ESP_LOGW(TAG, "factory MAC not readable, using a fixed serial number");
    }
    snprintf(buf, SETTINGS_SERIAL_MAX_LEN + 1, "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

static void settings_load(nvs_handle_t nvs, dap_settings_t *s)
{
    for (size_t i = 0; i < sizeof(pin_keys) / sizeof(pin_keys[0]); i++) {
        int8_t v;
        if (nvs_get_i8(nvs, pin_keys[i].key, &v) == ESP_OK) {
            *(int8_t *)((uint8_t *)&s->pins + pin_keys[i].offset) = v;
        }
    }

    size_t len = sizeof(s->serial);
    if (nvs_get_str(nvs, "serial", s->serial, &len) != ESP_OK) {
        s->serial[0] = '\0';
    }
}

esp_err_t settings_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition is full or from a newer format, erasing it");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }

    settings_set_defaults(&g_settings);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init failed (%s), using defaults", esp_err_to_name(err));
        return err;
    }

    nvs_handle_t nvs;
    err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "no saved settings, using defaults");
        return ESP_OK;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed (%s), using defaults", esp_err_to_name(err));
        return err;
    }

    dap_settings_t loaded = g_settings;
    settings_load(nvs, &loaded);
    nvs_close(nvs);

    const char *why = NULL;
    if (settings_validate_pins(&loaded.pins, &why) != ESP_OK) {
        ESP_LOGE(TAG, "saved pin map rejected (%s), using default pins", why);
        loaded.pins = g_settings.pins;
    }
    g_settings = loaded;
    return ESP_OK;
}

esp_err_t settings_save(const dap_settings_t *s)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }

    for (size_t i = 0; i < sizeof(pin_keys) / sizeof(pin_keys[0]) && err == ESP_OK; i++) {
        err = nvs_set_i8(nvs, pin_keys[i].key, *(const int8_t *)((const uint8_t *)&s->pins + pin_keys[i].offset));
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "serial", s->serial);
    }
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}
