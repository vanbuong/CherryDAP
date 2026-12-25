#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "console_cmds.h"
#include "settings.h"
#include "swj_clock.h"
#include "target_ctrl.h"
#include "uf2_update.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_console.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"

static const char *TAG = "console";

typedef struct {
    const char *name;
    size_t offset; /* in dap_pins_t */
    const char *what;
} pin_field_t;

static const pin_field_t pin_fields[] = {
    { "swclk", offsetof(dap_pins_t, swclk_tck), "SWCLK / TCK" },
    { "swdio", offsetof(dap_pins_t, swdio_tms), "SWDIO / TMS" },
    { "tdi", offsetof(dap_pins_t, tdi), "TDI" },
    { "tdo", offsetof(dap_pins_t, tdo), "TDO" },
    { "nreset", offsetof(dap_pins_t, nreset), "target reset" },
    { "uart_tx", offsetof(dap_pins_t, uart_tx), "USB2UART TX" },
    { "uart_rx", offsetof(dap_pins_t, uart_rx), "USB2UART RX" },
    { "ntrst", offsetof(dap_pins_t, ntrst), "JTAG nTRST (optional)" },
    { "power", offsetof(dap_pins_t, power), "target power enable (optional)" },
    { "swdio_dir", offsetof(dap_pins_t, swdio_dir), "SWDIO buffer direction (optional)" },
    { "button", offsetof(dap_pins_t, button), "push button (optional)" },
    { "led_pin", offsetof(dap_pins_t, led), "WS2812 status LED (optional)" },
    { "uart_dtr", offsetof(dap_pins_t, uart_dtr), "USB2UART DTR, active low (optional)" },
    { "uart_rts", offsetof(dap_pins_t, uart_rts), "USB2UART RTS, active low (optional)" },
};

static const char *const reset_names[] = {
    [RESET_NRST] = "nrst",
    [RESET_POR] = "por",
    [RESET_ARM_SWD_SOFT] = "arm_swd_soft",
};

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

static int8_t *pin_ptr(dap_pins_t *p, const pin_field_t *f)
{
    return (int8_t *)((uint8_t *)p + f->offset);
}

static void format_pin(char *buf, size_t len, int8_t pin)
{
    if (pin == PIN_NONE) {
        snprintf(buf, len, "none");
    } else {
        snprintf(buf, len, "GPIO%d", pin);
    }
}

static void format_reset_mask(char *buf, size_t len, uint8_t mask)
{
    buf[0] = '\0';
    for (size_t i = 0; i < COUNT_OF(reset_names); i++) {
        if (mask & (1U << i)) {
            if (buf[0] != '\0') {
                strlcat(buf, ",", len);
            }
            strlcat(buf, reset_names[i], len);
        }
    }
    if (buf[0] == '\0') {
        strlcpy(buf, "none", len);
    }
}

static void print_settings(void)
{
    char serial[SETTINGS_SERIAL_MAX_LEN + 1];
    char a[48], b[48];
    dap_settings_t saved_cfg;
    settings_get_saved(&saved_cfg);
    settings_get_serial(serial);

    printf("serial       : %s%s\n", serial, g_settings.serial[0] ? "" : " (from factory MAC)");
    if (strcmp(saved_cfg.serial, g_settings.serial) != 0) {
        printf("               saved: %s (after reboot)\n", saved_cfg.serial[0] ? saved_cfg.serial : "<from factory MAC>");
    }
    printf("nickname     : %s\n", g_settings.nickname[0] ? g_settings.nickname : "none");
    if (strcmp(saved_cfg.nickname, g_settings.nickname) != 0) {
        printf("               saved: %s (after reboot)\n", saved_cfg.nickname[0] ? saved_cfg.nickname : "none");
    }
    for (size_t i = 0; i < COUNT_OF(pin_fields); i++) {
        int8_t active = *pin_ptr(&g_settings.pins, &pin_fields[i]);
        int8_t saved = *pin_ptr(&saved_cfg.pins, &pin_fields[i]);
        format_pin(a, sizeof(a), active);
        printf("%-13s: %-7s %s", pin_fields[i].name, a, pin_fields[i].what);
        if (saved != active) {
            format_pin(b, sizeof(b), saved);
            printf("  [%s after reboot]", b);
        }
        printf("\n");
    }
    format_reset_mask(a, sizeof(a), saved_cfg.reset_mask);
    printf("reset        : %s\n", a);
    printf("reset_level  : %s\n", saved_cfg.reset_level ? "high" : "low");
    printf("power_on     : %s (at boot)%s\n", saved_cfg.power_on ? "on" : "off",
           target_has_power_pin() ? "" : ", no power pin set");
    printf("led          : %s, brightness %u%%\n", saved_cfg.led_enable ? "on" : "off", saved_cfg.led_brightness);
}

static void print_usage(void)
{
    printf("usage:\n"
           "  config                          show the settings\n"
           "  config set serial <text|auto>   custom USB serial number (max %d chars), auto = from factory MAC\n"
           "  config set nickname <text|none> appended to the USB product name (max %d chars)\n"
           "  config set <pin> <gpio|none>    pin: swclk swdio tdi tdo nreset uart_tx uart_rx\n"
           "                                  optional pins (none = unused): ntrst power swdio_dir button led_pin\n"
           "                                  uart_dtr uart_rts\n"
           "  config set reset <list|none>    target reset methods, comma separated: nrst,por,arm_swd_soft\n"
           "  config set reset_level <low|high>  nRESET level that resets the target\n"
           "  config set power_on <on|off>    target power at boot (power pin)\n"
           "  config set led <on|off>         status LED\n"
           "  config set led_brightness <0..100>\n"
           "  config reset                    restore default settings\n"
           "Pins, serial number and nickname take effect after 'reboot', the rest immediately.\n",
           SETTINGS_SERIAL_MAX_LEN, SETTINGS_NICKNAME_MAX_LEN);
}

static bool parse_on_off(const char *v, bool *out)
{
    if (strcmp(v, "on") == 0 || strcmp(v, "1") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(v, "off") == 0 || strcmp(v, "0") == 0) {
        *out = false;
        return true;
    }
    printf("error: expected on or off\n");
    return false;
}

static bool parse_reset_list(const char *v, uint8_t *out)
{
    char buf[64];
    uint8_t mask = 0;

    if (strcmp(v, "none") == 0) {
        *out = 0;
        return true;
    }
    strlcpy(buf, v, sizeof(buf));
    for (char *save = NULL, *tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        size_t i;
        for (i = 0; i < COUNT_OF(reset_names); i++) {
            if (strcmp(tok, reset_names[i]) == 0) {
                mask |= 1U << i;
                break;
            }
        }
        if (i == COUNT_OF(reset_names)) {
            printf("error: unknown reset method '%s' (nrst, por, arm_swd_soft)\n", tok);
            return false;
        }
    }
    *out = mask;
    return true;
}

static bool parse_text(const char *value, char *dst, size_t max_len, const char *what)
{
    /* the console splits its arguments at spaces */
    if (!settings_text_is_valid(value, max_len, false)) {
        printf("error: %s must be 1..%u printable ASCII characters without spaces\n", what, (unsigned)max_len);
        return false;
    }
    strcpy(dst, value);
    return true;
}

static int save(const dap_settings_t *next)
{
    esp_err_t err = settings_save(next);
    if (err != ESP_OK) {
        printf("error: saving to NVS failed (%s)\n", esp_err_to_name(err));
        return 1;
    }
    printf("saved\n");
    return 0;
}

static int config_set(const char *key, const char *value)
{
    dap_settings_t next;
    settings_get_saved(&next);

    if (strcmp(key, "serial") == 0) {
        if (strcmp(value, "auto") == 0) {
            next.serial[0] = '\0';
        } else if (!parse_text(value, next.serial, SETTINGS_SERIAL_MAX_LEN, "serial number")) {
            return 1;
        }
        return save(&next);
    }
    if (strcmp(key, "nickname") == 0) {
        if (strcmp(value, "none") == 0) {
            next.nickname[0] = '\0';
        } else if (!parse_text(value, next.nickname, SETTINGS_NICKNAME_MAX_LEN, "nickname")) {
            return 1;
        }
        return save(&next);
    }
    if (strcmp(key, "reset") == 0) {
        return parse_reset_list(value, &next.reset_mask) ? save(&next) : 1;
    }
    if (strcmp(key, "reset_level") == 0) {
        if (strcmp(value, "low") == 0) {
            next.reset_level = 0;
        } else if (strcmp(value, "high") == 0) {
            next.reset_level = 1;
        } else {
            printf("error: expected low or high\n");
            return 1;
        }
        return save(&next);
    }
    if (strcmp(key, "power_on") == 0) {
        return parse_on_off(value, &next.power_on) ? save(&next) : 1;
    }
    if (strcmp(key, "led") == 0) {
        return parse_on_off(value, &next.led_enable) ? save(&next) : 1;
    }
    if (strcmp(key, "led_brightness") == 0) {
        char *end = NULL;
        long v = strtol(value, &end, 10);
        if (end == value || *end != '\0' || v < 0 || v > 100) {
            printf("error: brightness is 0..100\n");
            return 1;
        }
        next.led_brightness = (uint8_t)v;
        return save(&next);
    }

    for (size_t i = 0; i < COUNT_OF(pin_fields); i++) {
        if (strcmp(key, pin_fields[i].name) != 0) {
            continue;
        }
        long gpio;
        if (strcmp(value, "none") == 0) {
            gpio = PIN_NONE;
        } else {
            char *end = NULL;
            gpio = strtol(value, &end, 10);
            if (end == value || *end != '\0' || gpio < 0 || gpio > 127) {
                printf("error: '%s' is not a GPIO number\n", value);
                return 1;
            }
        }
        *pin_ptr(&next.pins, &pin_fields[i]) = (int8_t)gpio;

        const char *why = NULL;
        if (settings_validate_pins(&next.pins, &why) != ESP_OK) {
            printf("error: %s\n", why);
            return 1;
        }
        int ret = save(&next);
        if (ret == 0) {
            printf("run 'reboot' to apply the new pin\n");
        }
        return ret;
    }

    printf("error: unknown setting '%s'\n", key);
    print_usage();
    return 1;
}

static int cmd_config(int argc, char **argv)
{
    if (argc == 1) {
        print_settings();
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "reset") == 0) {
        dap_settings_t next, saved;
        settings_set_defaults(&next);
        settings_get_saved(&saved);
        strcpy(next.hw_ver, saved.hw_ver); /* describes the hardware, not a preference */
        int ret = save(&next);
        if (ret == 0) {
            printf("run 'reboot' to apply the default pins, serial number and nickname\n");
        }
        return ret;
    }
    if (argc == 4 && strcmp(argv[1], "set") == 0) {
        return config_set(argv[2], argv[3]);
    }
    print_usage();
    return 1;
}

static int cmd_target(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "reset") == 0) {
        uint8_t mask = 0;
        if (argc == 3 && !parse_reset_list(argv[2], &mask)) {
            return 1;
        }
        if (mask == 0 && g_settings.reset_mask == 0) {
            printf("no reset method enabled (config set reset ...)\n");
            return 1;
        }
        target_request_reset(mask);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "power") == 0) {
        bool on;
        if (!parse_on_off(argv[2], &on)) {
            return 1;
        }
        if (!target_has_power_pin()) {
            printf("error: no power pin set (config set power <gpio>)\n");
            return 1;
        }
        target_set_power(on);
        return 0;
    }
    printf("usage:\n"
           "  target reset [methods]   reset the target now (default: configured methods)\n"
           "  target power <on|off>    switch target power (power pin)\n");
    return 1;
}

static int cmd_info(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip;
    char serial[SETTINGS_SERIAL_MAX_LEN + 1];

    esp_chip_info(&chip);
    settings_get_serial(serial);
    printf("model    : CherryDAP ESP32-P4\n");
    printf("firmware : %s (%s %s)\n", app->version, app->date, app->time);
    printf("esp-idf  : %s\n", esp_get_idf_version());
    printf("chip     : ESP32-P4 rev v%d.%d, %d cores\n", chip.revision / 100, chip.revision % 100, chip.cores);
    printf("serial   : %s\n", serial);
    printf("nickname : %s\n", g_settings.nickname[0] ? g_settings.nickname : "none");
    printf("app slot : %s%s\n", esp_ota_get_running_partition()->label,
           uf2_update_was_rolled_back() ? " (the last update did not start and was undone)" : "");
    printf("max clock: %lu kHz (SWCLK/TCK)\n", (unsigned long)(swj_clock_max() / 1000U));
    return 0;
}

static int cmd_update(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("rebooting into update mode, copy a .uf2 file to the USB drive\n");
    uf2_update_request(UF2_REASON_CONSOLE);
    return 0;
}

static int cmd_download(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    system_enter_download_mode();
    return 0;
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
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_config = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_config.prompt = "cherrydap>";

    /* runs on the configured console port: USB Serial/JTAG (see sdkconfig.defaults) */
    esp_err_t err = esp_console_new_repl_stdio(&repl_config, &repl);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "console init failed (%s)", esp_err_to_name(err));
        return;
    }

    const esp_console_cmd_t cmds[] = {
        { .command = "config", .help = "Show or change the saved settings, 'config help' for usage", .func = cmd_config },
        { .command = "target", .help = "Reset the target or switch its power, 'target help' for usage", .func = cmd_target },
        { .command = "info", .help = "Firmware version, chip, serial number", .func = cmd_info },
        { .command = "update", .help = "Reboot into update mode: USB drive that accepts a .uf2 firmware file", .func = cmd_update },
        { .command = "download", .help = "Reboot into ROM download mode (flash over the USB Serial/JTAG port)", .func = cmd_download },
        { .command = "reboot", .help = "Restart the probe (applies saved settings)", .func = cmd_reboot },
    };
    for (size_t i = 0; i < COUNT_OF(cmds); i++) {
        ESP_ERROR_CHECK(esp_console_cmd_register(&cmds[i]));
    }
    ESP_ERROR_CHECK(esp_console_register_help_command());
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
