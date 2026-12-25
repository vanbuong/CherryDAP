#pragma once
#include <stdint.h>
#include "gpio.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "settings.h"

#ifndef __STATIC_INLINE
#define __STATIC_INLINE static inline
#endif

#ifndef __WEAK
#define __WEAK __attribute__((weak))
#endif

/*
 * DAP pins come from the settings saved in NVS (see settings.c, "config" console command).
 * Defaults for the ESP32-P4X-Function-EV-Board, all on header J1:
 *
 *   Signal          GPIO     J1 pin
 *   SWCLK / TCK     GPIO21   11
 *   SWDIO / TMS     GPIO22   12
 *   TDI             GPIO23   7
 *   TDO             GPIO6    15
 *   nRESET          GPIO5    16
 *   UART TX (out)   GPIO4    18   -> connect to target RX
 *   UART RX (in)    GPIO3    19   -> connect to target TX
 *   GND             -        14 / 20
 *
 * The defaults avoid GPIO7/8 (on-board I2C), GPIO26/27 (LCD backlight/reset),
 * GPIO37/38 (UART0 boot log), GPIO53 (audio PA enable), GPIO54 (ESP32-C6 reset)
 * and GPIO34..38 (strapping pins).
 */
#define PIN_SWCLK_TCK               (g_settings.pins.swclk_tck)
#define PIN_SWDIO_TMS               (g_settings.pins.swdio_tms)
#define PIN_TDI                     (g_settings.pins.tdi)
#define PIN_TDO                     (g_settings.pins.tdo)
#define PIN_nRESET                  (g_settings.pins.nreset)
/* optional pins, PIN_NONE (-1) when not used */
#define PIN_nTRST                   (g_settings.pins.ntrst)
#define PIN_SWDIO_DIR               (g_settings.pins.swdio_dir)

#define DAP_UART_TX                 ((gpio_num_t)g_settings.pins.uart_tx)
#define DAP_UART_RX                 ((gpio_num_t)g_settings.pins.uart_rx)

/* Only used by DAP.c's default Set_Clock_Delay(), which swj_clock.c replaces */
#define DAP_CPU_CLOCK 0U

/* Firmware version (PROJECT_VER) for DAP_Info "Product Firmware Version"; returns length incl. NUL */
uint8_t dap_get_firmware_version_string(char *str);

/* Microsecond timestamp, matches TIMESTAMP_CLOCK (1 MHz) in DAP_config.h */
static inline uint32_t dap_get_time_stamp(void)
{
    return (uint32_t)esp_timer_get_time();
}
