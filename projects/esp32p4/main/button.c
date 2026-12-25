#include "button.h"
#include "settings.h"
#include "target_ctrl.h"
#include "uf2_update.h"
#include "gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

static const char *TAG = "button";

#define POLL_MS         10
#define DEBOUNCE_TICKS  3                 /* 30 ms */
#define DOUBLE_GAP_MS   300               /* max release time between the clicks of a double click */
#define LONG_PRESS_MS   1000

typedef enum {
    BTN_IDLE,
    BTN_DOWN,       /* first press */
    BTN_UP_WAIT,    /* released, waiting whether a second click follows */
    BTN_DOWN2,      /* second press */
    BTN_LONG_DONE,  /* long press handled, wait for release */
} btn_state_t;

static btn_state_t s_state;
static bool s_pressed;
static uint8_t s_debounce;
static uint32_t s_ticks;
static bool s_update_mode;

static void leave_update_mode(void)
{
    ESP_LOGI(TAG, "leaving update mode");
    esp_restart();
}

static void on_single(void)
{
    if (s_update_mode) {
        leave_update_mode();
        return;
    }
    ESP_LOGI(TAG, "single click: reset target");
    target_request_reset(0);
}

static void on_double(void)
{
    if (s_update_mode) {
        leave_update_mode();
        return;
    }
    ESP_LOGI(TAG, "double click: enter ROM download mode");
    system_enter_download_mode();
}

static void on_long(void)
{
    if (s_update_mode) {
        leave_update_mode();
        return;
    }
    ESP_LOGI(TAG, "long press: enter update mode");
    uf2_update_request(UF2_REASON_BUTTON);
}

static void button_poll(void *arg)
{
    (void)arg;
    bool raw = gpio_read(g_settings.pins.button) == 0; /* active low */

    /* debounce */
    if (raw != s_pressed) {
        if (++s_debounce < DEBOUNCE_TICKS) {
            return;
        }
        s_pressed = raw;
        s_debounce = 0;
    } else {
        s_debounce = 0;
    }

    s_ticks++;
    switch (s_state) {
        case BTN_IDLE:
            if (s_pressed) {
                s_state = BTN_DOWN;
                s_ticks = 0;
            }
            break;
        case BTN_DOWN:
            if (!s_pressed) {
                s_state = BTN_UP_WAIT;
                s_ticks = 0;
            } else if (s_ticks * POLL_MS >= LONG_PRESS_MS) {
                s_state = BTN_LONG_DONE;
                on_long();
            }
            break;
        case BTN_UP_WAIT:
            if (s_pressed) {
                s_state = BTN_DOWN2;
            } else if (s_ticks * POLL_MS >= DOUBLE_GAP_MS) {
                s_state = BTN_IDLE;
                on_single();
            }
            break;
        case BTN_DOWN2:
            if (!s_pressed) {
                s_state = BTN_IDLE;
                on_double();
            }
            break;
        case BTN_LONG_DONE:
            if (!s_pressed) {
                s_state = BTN_IDLE;
            }
            break;
    }
}

void button_init(bool update_mode)
{
    s_update_mode = update_mode;
    if (g_settings.pins.button == PIN_NONE) {
        return;
    }
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << g_settings.pins.button,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    const esp_timer_create_args_t args = {
        .callback = button_poll,
        .name = "button",
    };
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, POLL_MS * 1000));
}
