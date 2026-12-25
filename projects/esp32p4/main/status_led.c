#include <math.h>
#include "status_led.h"
#include "settings.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "led_strip.h"

static const char *TAG = "status_led";

typedef struct {
    uint8_t r, g, b;
} color_t;

static const color_t COLOR_BLUE = { 0, 0, 255 };
static const color_t COLOR_WHITE = { 255, 255, 255 };
static const color_t COLOR_PINK = { 255, 105, 180 };
static const color_t COLOR_GREEN = { 0, 255, 0 };

#define LED_REFRESH_US (20 * 1000)

static led_strip_handle_t s_strip;
static volatile bool s_connected;
static volatile bool s_running;
static bool s_update_mode;
static int64_t s_last_refresh;

void status_led_set_connected(bool on)
{
    s_connected = on;
}

void status_led_set_running(bool on)
{
    s_running = on;
}

void status_led_set_update_mode(void)
{
    s_update_mode = true;
}

/* hue 0..359, full saturation */
static color_t rainbow(uint32_t hue)
{
    uint8_t up = (uint8_t)((hue % 60) * 255 / 60);
    uint8_t down = 255 - up;
    switch (hue / 60) {
        case 0:
            return (color_t){ 255, up, 0 };
        case 1:
            return (color_t){ down, 255, 0 };
        case 2:
            return (color_t){ 0, 255, up };
        case 3:
            return (color_t){ 0, down, 255 };
        case 4:
            return (color_t){ up, 0, 255 };
        default:
            return (color_t){ 255, 0, down };
    }
}

static uint8_t lerp_u8(uint8_t a, uint8_t b, float t)
{
    return (uint8_t)((float)a + ((float)b - (float)a) * t);
}

static color_t scale(color_t c, float factor_percent)
{
    color_t r = {
        (uint8_t)(c.r * factor_percent / 100.0f),
        (uint8_t)(c.g * factor_percent / 100.0f),
        (uint8_t)(c.b * factor_percent / 100.0f),
    };
    return r;
}

void status_led_init(void)
{
    if (g_settings.pins.led == PIN_NONE) {
        return;
    }

    led_strip_config_t strip_config = {
        .strip_gpio_num = g_settings.pins.led,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    led_strip_rmt_config_t rmt_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    esp_err_t err = led_strip_new_rmt_device(&strip_config, &rmt_config, &s_strip);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "WS2812 on GPIO%d failed (%s)", g_settings.pins.led, esp_err_to_name(err));
        s_strip = NULL;
        return;
    }
    led_strip_clear(s_strip);
}

void status_led_handle(void)
{
    if (s_strip == NULL) {
        return;
    }
    int64_t now = esp_timer_get_time();
    if (now - s_last_refresh < LED_REFRESH_US) {
        return;
    }
    s_last_refresh = now;

    if (!g_settings.led_enable) {
        led_strip_clear(s_strip);
        return;
    }

    uint32_t ms = (uint32_t)(now / 1000);
    float brightness = g_settings.led_brightness;
    color_t c;

    if (s_update_mode) {
        c = scale(rainbow((ms / 6) % 360), brightness);
    } else if (s_running) {
        /* breathing blue, 2 s period */
        float t = (float)(ms % 2000) / 2000.0f;
        float breath = (sinf(2.0f * (float)M_PI * t - (float)M_PI / 2.0f) + 1.0f) / 2.0f;
        c = scale(COLOR_BLUE, breath * brightness);
    } else if (s_connected) {
        c = scale(COLOR_GREEN, brightness);
    } else {
        /* idle: blue -> pink -> white, 1 s per step */
        static const color_t idle[3] = { COLOR_BLUE, COLOR_PINK, COLOR_WHITE };
        uint32_t seg = (ms % 3000) / 1000;
        float t = (float)(ms % 1000) / 1000.0f;
        const color_t a = idle[seg], b = idle[(seg + 1) % 3];
        color_t mix = { lerp_u8(a.r, b.r, t), lerp_u8(a.g, b.g, t), lerp_u8(a.b, b.b, t) };
        c = scale(mix, brightness);
    }

    led_strip_set_pixel(s_strip, 0, c.r, c.g, c.b);
    led_strip_refresh(s_strip);
}
