#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "console_cmds.h"
#include "settings.h"
#include "esp_console.h"
#include "esp_log.h"
#include "esp_system.h"

static const char *TAG = "console";

typedef struct {
    const char *name;
    int8_t *(*field)(dap_pins_t *p);
} pin_field_t;

#define PIN_FIELD(fn, member) \
    static int8_t *fn(dap_pins_t *p) { return &p->member; }
PIN_FIELD(f_swclk, swclk_tck)
PIN_FIELD(f_swdio, swdio_tms)
PIN_FIELD(f_tdi, tdi)
PIN_FIELD(f_tdo, tdo)
PIN_FIELD(f_nreset, nreset)
PIN_FIELD(f_uart_tx, uart_tx)
PIN_FIELD(f_uart_rx, uart_rx)

static const pin_field_t pin_fields[] = {
    { "swclk", f_swclk },
    { "swdio", f_swdio },
    { "tdi", f_tdi },
    { "tdo", f_tdo },
    { "nreset", f_nreset },
    { "uart_tx", f_uart_tx },
    { "uart_rx", f_uart_rx },
};

#define PIN_FIELD_COUNT (sizeof(pin_fields) / sizeof(pin_fields[0]))

/* Settings as stored in NVS (may differ from g_settings until the next reboot) */
static dap_settings_t s_pending;

static void print_settings(const dap_settings_t *s)
{
    char serial[SETTINGS_SERIAL_MAX_LEN + 1];
    settings_get_serial(serial);

    printf("serial   : %s%s\n", serial, g_settings.serial[0] ? "" : " (from factory MAC)");
    if (strcmp(s->serial, g_settings.serial) != 0) {
        printf("           saved: %s (after reboot)\n", s->serial[0] ? s->serial : "<from factory MAC>");
    }
    for (size_t i = 0; i < PIN_FIELD_COUNT; i++) {
        int8_t active = *pin_fields[i].field(&g_settings.pins);
        int8_t saved = *pin_fields[i].field((dap_pins_t *)&s->pins);
        printf("%-9s: GPIO%d", pin_fields[i].name, active);
        if (saved != active) {
            printf("  (GPIO%d after reboot)", saved);
        }
        printf("\n");
    }
}

static void print_usage(void)
{
    printf("usage:\n"
           "  config                       show the settings\n"
           "  config set serial <text>     custom USB serial number (max %d chars)\n"
           "  config set serial auto       derive the serial number from the factory MAC\n"
           "  config set <pin> <gpio>      pin: swclk swdio tdi tdo nreset uart_tx uart_rx\n"
           "  config reset                 restore default settings\n"
           "Changes are saved to flash and take effect after 'reboot'.\n",
           SETTINGS_SERIAL_MAX_LEN);
}

static int save_pending(dap_settings_t *next)
{
    esp_err_t err = settings_save(next);
    if (err != ESP_OK) {
        printf("error: saving to NVS failed (%s)\n", esp_err_to_name(err));
        return 1;
    }
    s_pending = *next;
    printf("saved, run 'reboot' to apply\n");
    return 0;
}

static int cmd_config(int argc, char **argv)
{
    if (argc == 1) {
        print_settings(&s_pending);
        return 0;
    }

    if (argc == 2 && strcmp(argv[1], "reset") == 0) {
        dap_settings_t next;
        settings_set_defaults(&next);
        return save_pending(&next);
    }

    if (argc == 4 && strcmp(argv[1], "set") == 0) {
        dap_settings_t next = s_pending;
        const char *key = argv[2];
        const char *value = argv[3];

        if (strcmp(key, "serial") == 0) {
            if (strcmp(value, "auto") == 0) {
                next.serial[0] = '\0';
            } else {
                size_t len = strlen(value);
                if (len == 0 || len > SETTINGS_SERIAL_MAX_LEN) {
                    printf("error: serial number must be 1..%d characters\n", SETTINGS_SERIAL_MAX_LEN);
                    return 1;
                }
                for (size_t i = 0; i < len; i++) {
                    if (value[i] < 0x21 || value[i] > 0x7E) {
                        printf("error: serial number must be printable ASCII without spaces\n");
                        return 1;
                    }
                }
                strcpy(next.serial, value);
            }
            return save_pending(&next);
        }

        for (size_t i = 0; i < PIN_FIELD_COUNT; i++) {
            if (strcmp(key, pin_fields[i].name) == 0) {
                char *end = NULL;
                long gpio = strtol(value, &end, 10);
                if (end == value || *end != '\0' || gpio < 0 || gpio > 127) {
                    printf("error: '%s' is not a GPIO number\n", value);
                    return 1;
                }
                *pin_fields[i].field(&next.pins) = (int8_t)gpio;

                const char *why = NULL;
                if (settings_validate_pins(&next.pins, &why) != ESP_OK) {
                    printf("error: %s\n", why);
                    return 1;
                }
                return save_pending(&next);
            }
        }
        printf("error: unknown setting '%s'\n", key);
    }

    print_usage();
    return 1;
}

static int cmd_reboot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    esp_restart();
    return 0;
}

void console_cmds_start(void)
{
    s_pending = g_settings;

    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_config = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_config.prompt = "cherrydap>";
    esp_console_dev_uart_config_t uart_config = ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();

    esp_err_t err = esp_console_new_repl_uart(&uart_config, &repl_config, &repl);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "console init failed (%s)", esp_err_to_name(err));
        return;
    }

    const esp_console_cmd_t config_cmd = {
        .command = "config",
        .help = "Show or change the saved settings (serial number, pin map). Run 'config help' for usage.",
        .func = cmd_config,
    };
    const esp_console_cmd_t reboot_cmd = {
        .command = "reboot",
        .help = "Restart the probe (applies saved settings)",
        .func = cmd_reboot,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&config_cmd));
    ESP_ERROR_CHECK(esp_console_cmd_register(&reboot_cmd));
    ESP_ERROR_CHECK(esp_console_register_help_command());
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
