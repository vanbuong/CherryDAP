#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "settings.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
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
#define DEFAULT_PIN_BUTTON    35 /* BOOT button on the EV board (strapping pin, plain input after boot) */

/* UART0 TX/RX: the ROM boot log goes out here, and both are strapping pins */
#define CONSOLE_UART_TX_PIN 37
#define CONSOLE_UART_RX_PIN 38

dap_settings_t g_settings;

static dap_settings_t s_saved;
static SemaphoreHandle_t s_lock; /* protects s_saved and the NVS write sequence */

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
    { "pin_ntrst", offsetof(dap_pins_t, ntrst) },
    { "pin_power", offsetof(dap_pins_t, power) },
    { "pin_swdio_dir", offsetof(dap_pins_t, swdio_dir) },
    { "pin_button", offsetof(dap_pins_t, button) },
    { "pin_led", offsetof(dap_pins_t, led) },
    { "pin_uart_dtr", offsetof(dap_pins_t, uart_dtr) },
    { "pin_uart_rts", offsetof(dap_pins_t, uart_rts) },
};

typedef struct {
    const char *key;
    size_t offset;
} u8_key_t;

static const u8_key_t u8_keys[] = {
    { "reset_mask", offsetof(dap_settings_t, reset_mask) },
    { "reset_level", offsetof(dap_settings_t, reset_level) },
    { "power_on", offsetof(dap_settings_t, power_on) },
    { "led_enable", offsetof(dap_settings_t, led_enable) },
    { "led_bright", offsetof(dap_settings_t, led_brightness) },
};

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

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
    s->pins.ntrst = PIN_NONE;
    s->pins.power = PIN_NONE;
    s->pins.swdio_dir = PIN_NONE;
    s->pins.button = DEFAULT_PIN_BUTTON;
    s->pins.led = PIN_NONE;
    s->pins.uart_dtr = PIN_NONE;
    s->pins.uart_rts = PIN_NONE;
    s->reset_mask = 1U << RESET_NRST;
    s->reset_level = 0;
    s->power_on = true;
    s->led_enable = true;
    s->led_brightness = 30;
}

esp_err_t settings_validate_pins(const dap_pins_t *pins, const char **why)
{
    const int8_t *p = (const int8_t *)pins;
    const size_t n = sizeof(dap_pins_t) / sizeof(int8_t);
    const size_t button_idx = offsetof(dap_pins_t, button) / sizeof(int8_t);

    for (size_t i = 0; i < n; i++) {
        if (p[i] == PIN_NONE) {
            if (i < DAP_PINS_REQUIRED) {
                *why = "SWD/JTAG/UART pins cannot be disabled";
                return ESP_ERR_INVALID_ARG;
            }
            continue;
        }
        /* the button is only read, every other pin is driven */
        bool valid = (i == button_idx) ? GPIO_IS_VALID_GPIO(p[i]) : GPIO_IS_VALID_OUTPUT_GPIO(p[i]);
        if (!valid) {
            *why = "not a valid GPIO for this function";
            return ESP_ERR_INVALID_ARG;
        }
        if (p[i] == CONSOLE_UART_TX_PIN || p[i] == CONSOLE_UART_RX_PIN) {
            *why = "GPIO37/38 are reserved (UART0 boot log, strapping pins)";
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
    for (size_t i = 0; i < COUNT_OF(pin_keys); i++) {
        int8_t v;
        if (nvs_get_i8(nvs, pin_keys[i].key, &v) == ESP_OK) {
            *(int8_t *)((uint8_t *)&s->pins + pin_keys[i].offset) = v;
        }
    }
    for (size_t i = 0; i < COUNT_OF(u8_keys); i++) {
        uint8_t v;
        if (nvs_get_u8(nvs, u8_keys[i].key, &v) == ESP_OK) {
            *((uint8_t *)s + u8_keys[i].offset) = v;
        }
    }
    s->power_on = !!*(uint8_t *)&s->power_on;
    s->led_enable = !!*(uint8_t *)&s->led_enable;
    s->reset_level = s->reset_level ? 1 : 0;
    if (s->led_brightness > 100) {
        s->led_brightness = 100;
    }

    size_t len = sizeof(s->serial);
    if (nvs_get_str(nvs, "serial", s->serial, &len) != ESP_OK) {
        s->serial[0] = '\0';
    }
    len = sizeof(s->nickname);
    if (nvs_get_str(nvs, "nickname", s->nickname, &len) != ESP_OK) {
        s->nickname[0] = '\0';
    }
    len = sizeof(s->hw_ver);
    if (nvs_get_str(nvs, "hw_ver", s->hw_ver, &len) != ESP_OK) {
        s->hw_ver[0] = '\0';
    }
}

static esp_err_t load_from_nvs(void)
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

esp_err_t settings_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = load_from_nvs();
    s_saved = g_settings;
    return err;
}

void settings_get_saved(dap_settings_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_saved;
    xSemaphoreGive(s_lock);
}

bool settings_text_is_valid(const char *text, size_t max_len, bool allow_space)
{
    size_t len = strlen(text);
    if (len == 0 || len > max_len) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (text[i] < (allow_space ? 0x20 : 0x21) || text[i] > 0x7E) {
            return false;
        }
    }
    return true;
}

static esp_err_t save_to_nvs(const dap_settings_t *s)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }

    for (size_t i = 0; i < COUNT_OF(pin_keys) && err == ESP_OK; i++) {
        err = nvs_set_i8(nvs, pin_keys[i].key, *(const int8_t *)((const uint8_t *)&s->pins + pin_keys[i].offset));
    }
    for (size_t i = 0; i < COUNT_OF(u8_keys) && err == ESP_OK; i++) {
        err = nvs_set_u8(nvs, u8_keys[i].key, *((const uint8_t *)s + u8_keys[i].offset));
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "serial", s->serial);
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "nickname", s->nickname);
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "hw_ver", s->hw_ver);
    }
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

esp_err_t settings_save(const dap_settings_t *s)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = save_to_nvs(s);
    if (err == ESP_OK) {
        s_saved = *s;

        /* safe to change while running; pins, serial number and nickname wait for the next boot */
        g_settings.reset_mask = s->reset_mask;
        g_settings.reset_level = s->reset_level;
        g_settings.power_on = s->power_on;
        g_settings.led_enable = s->led_enable;
        g_settings.led_brightness = s->led_brightness;
    }
    xSemaphoreGive(s_lock);
    return err;
}
