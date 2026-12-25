#pragma once
/*
 * Fast pin access for the DAP bit-bang loops.
 *
 * The IDF driver (gpio_set_level, gpio_set_direction, ...) validates its arguments and takes a
 * spinlock on every call, which is far too slow for SWD/JTAG bit-banging. dap_gpio_setup() configures
 * a pin once through the driver (GPIO matrix, input buffer, pull-up), afterwards the helpers below
 * only touch the GPIO output / output-enable registers, like HSLink-Pro does with HPM's fast GPIO.
 */
#include <stdbool.h>
#include <stdint.h>
#include "driver/gpio.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"

enum {
    GPIO_INPUT_MODE = 0, /*!< input, output driver off */
    GPIO_OUTPUT_MODE,    /*!< output driver on (input stays readable) */
    GPIO_INPUT_PP_MODE,  /*!< input with pull-up */
};

/* One-time configuration: route the pin to the GPIO matrix, keep its input buffer on,
 * enable the pull-up and leave the output driver off. */
static inline void dap_gpio_setup(int pin)
{
    if (pin < 0) {
        return;
    }
    gpio_reset_pin((gpio_num_t)pin);
    gpio_set_direction((gpio_num_t)pin, GPIO_MODE_INPUT_OUTPUT);
    gpio_set_pull_mode((gpio_num_t)pin, GPIO_PULLUP_ONLY);
    gpio_ll_output_disable(&GPIO, (uint32_t)pin);
}

/* gpio_ll_set_level()/gpio_ll_get_level() call ROM functions on ESP32-P4 (HAL GPIO_USE_ROM_API),
 * so access the set/clear and input registers directly, as the HAL's non-ROM branch does. */
__attribute__((always_inline)) static inline void gpio_write(int pin, uint32_t level)
{
    if (pin < 32) {
        if (level) {
            GPIO.out_w1ts.val = 1UL << pin;
        } else {
            GPIO.out_w1tc.val = 1UL << pin;
        }
    } else {
        if (level) {
            GPIO.out1_w1ts.val = 1UL << (pin - 32);
        } else {
            GPIO.out1_w1tc.val = 1UL << (pin - 32);
        }
    }
}

__attribute__((always_inline)) static inline int gpio_read(int pin)
{
    if (pin < 32) {
        return (GPIO.in.in_data_next >> pin) & 0x1;
    }
    return (GPIO.in1.in1_data_next >> (pin - 32)) & 0x1;
}

__attribute__((always_inline)) static inline void gpio_set_mode(int pin, uint32_t mode)
{
    if (mode == GPIO_OUTPUT_MODE) {
        gpio_ll_output_enable(&GPIO, (uint32_t)pin);
    } else {
        /* the pull-up configured in dap_gpio_setup() stays on in both input modes */
        gpio_ll_output_disable(&GPIO, (uint32_t)pin);
    }
}
