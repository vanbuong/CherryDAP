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

#ifndef __STATIC_INLINE
#define __STATIC_INLINE static inline
#endif

#ifndef __WEAK
#define __WEAK __attribute__((weak))
#endif

/*
 * Pin map for ESP32-P4X-Function-EV-Board (also valid for ESP32-P4-Function-EV-Board).
 * All signals are on the 40-pin header J1:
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
 * Avoided on purpose: GPIO7/8 (on-board I2C), GPIO26/27 (LCD backlight/reset),
 * GPIO37/38 (UART0 console), GPIO53 (audio PA enable), GPIO54 (ESP32-C6 reset),
 * GPIO34..38 (strapping pins).
 */
#define PIN_SWCLK_TCK               GPIO_NUM_21
#define PIN_SWDIO_TMS               GPIO_NUM_22
#define PIN_TDI                     GPIO_NUM_23
#define PIN_TDO                     GPIO_NUM_6
#define PIN_nRESET                  GPIO_NUM_5

#define DAP_UART_TX                 GPIO_NUM_4
#define DAP_UART_RX                 GPIO_NUM_3

#define DAP_CPU_CLOCK 0U

/* Microsecond timestamp, matches TIMESTAMP_CLOCK (1 MHz) in DAP_config.h */
static inline uint32_t dap_get_time_stamp(void)
{
    return (uint32_t)esp_timer_get_time();
}
