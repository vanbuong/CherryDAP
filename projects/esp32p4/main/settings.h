#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Longest serial number that fits CherryDAP's serial_number_dynamic[] (incl. NUL) */
#define SETTINGS_SERIAL_MAX_LEN 35

typedef struct {
    int8_t swclk_tck;
    int8_t swdio_tms;
    int8_t tdi;
    int8_t tdo;
    int8_t nreset;
    int8_t uart_tx;
    int8_t uart_rx;
} dap_pins_t;

typedef struct {
    dap_pins_t pins;
    /* Custom USB serial number; empty = derive it from the chip's factory MAC */
    char serial[SETTINGS_SERIAL_MAX_LEN + 1];
} dap_settings_t;

/* Active settings, loaded from NVS at boot. Changes are saved to NVS and take effect after reboot. */
extern dap_settings_t g_settings;

/* Initialise NVS and load the settings (falls back to defaults for missing keys) */
esp_err_t settings_init(void);

/* Restore defaults (in RAM only, call settings_save() to persist) */
void settings_set_defaults(dap_settings_t *s);

/* Persist s to NVS */
esp_err_t settings_save(const dap_settings_t *s);

/* Check a pin map: valid output GPIOs, no duplicates, console UART pins left alone */
esp_err_t settings_validate_pins(const dap_pins_t *pins, const char **why);

/* Fill buf (at least SETTINGS_SERIAL_MAX_LEN + 1 bytes) with the serial number in use */
void settings_get_serial(char *buf);

#ifdef __cplusplus
}
#endif
