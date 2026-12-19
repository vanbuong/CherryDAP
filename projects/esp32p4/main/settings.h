#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Longest serial number that fits CherryDAP's serial_number_dynamic[] (incl. NUL) */
#define SETTINGS_SERIAL_MAX_LEN   35
#define SETTINGS_NICKNAME_MAX_LEN 32

/* GPIO number of an optional pin that is not used */
#define PIN_NONE (-1)

typedef struct {
    /* required */
    int8_t swclk_tck;
    int8_t swdio_tms;
    int8_t tdi;
    int8_t tdo;
    int8_t nreset;
    int8_t uart_tx;
    int8_t uart_rx;
    /* optional, PIN_NONE = not used */
    int8_t ntrst;     /* JTAG nTRST */
    int8_t power;     /* target power enable (drives a load switch), used by the "por" reset */
    int8_t swdio_dir; /* direction of an external SWDIO level-shifter: 1 = probe drives, 0 = target drives */
    int8_t button;    /* push button, active low (BOOT button on the EV board) */
    int8_t led;       /* WS2812 status LED data pin */
} dap_pins_t;

#define DAP_PINS_REQUIRED 7 /* the first 7 members of dap_pins_t must be valid GPIOs */

/* Bits of dap_settings_t.reset_mask: what a target reset (button click, "target reset") does */
typedef enum {
    RESET_NRST = 0,     /* pulse the nRESET pin */
    RESET_POR,          /* power-cycle the target via the power pin */
    RESET_ARM_SWD_SOFT, /* write SYSRESETREQ to the Arm Cortex-M AIRCR register over SWD */
} reset_method_t;

typedef struct {
    dap_pins_t pins;
    /* Custom USB serial number; empty = derive it from the chip's factory MAC */
    char serial[SETTINGS_SERIAL_MAX_LEN + 1];
    /* Shown in the USB product string, e.g. "CherryDAP CMSIS-DAP (bench-1)" */
    char nickname[SETTINGS_NICKNAME_MAX_LEN + 1];
    uint8_t reset_mask;      /* bit set of reset_method_t */
    uint8_t reset_level;     /* nRESET level while asserting reset (0 = active low) */
    bool power_on;           /* target power at boot, if a power pin is set */
    bool led_enable;
    uint8_t led_brightness;  /* 0..100 %, as in HSLink-Pro */
} dap_settings_t;

/* Active settings, loaded from NVS at boot. Changes are saved to NVS and take effect after reboot. */
extern dap_settings_t g_settings;

/* Initialise NVS and load the settings (falls back to defaults for missing keys) */
esp_err_t settings_init(void);

/* Restore defaults (in RAM only, call settings_save() to persist) */
void settings_set_defaults(dap_settings_t *s);

/* Persist s to NVS */
esp_err_t settings_save(const dap_settings_t *s);

/* Check a pin map: valid GPIOs, no duplicates, console UART pins left alone */
esp_err_t settings_validate_pins(const dap_pins_t *pins, const char **why);

/* Fill buf (at least SETTINGS_SERIAL_MAX_LEN + 1 bytes) with the serial number in use */
void settings_get_serial(char *buf);

#ifdef __cplusplus
}
#endif
