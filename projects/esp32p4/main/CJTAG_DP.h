/*
 * Copyright (c) 2025 runcheng,lu
 * ESP32-P4 port: pin access functions rewritten for the ESP GPIO matrix.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 */

#ifndef CJTAG_DP_H_
#define CJTAG_DP_H_

#include "DAP_config.h"
#include "DAP.h"

#ifndef USE_SHORT_CONNECT_SEQ
#define USE_SHORT_CONNECT_SEQ 0
#endif

#ifndef USE_JLINK_STANDARD_SEQUENCE
#define USE_JLINK_STANDARD_SEQUENCE 1
#endif

#ifndef USE_OSCAN1_NOT_LOGIC_RESET
#define USE_OSCAN1_NOT_LOGIC_RESET 0
#endif

// CJTAG pin I/O (ESP32-P4 port) -------------------------
// TCKC is the SWCLK/TCK pin, TMSC the SWDIO/TMS pin; see gpio.h for the fast register access.

__STATIC_FORCEINLINE uint32_t PIN_CJTAG_TCK_IN(void)
{
    return gpio_read(PIN_SWCLK_TCK);
}

__STATIC_FORCEINLINE void PIN_CJTAG_TCK_SET(void)
{
    gpio_write(PIN_SWCLK_TCK, 1U);
}

__STATIC_FORCEINLINE void PIN_CJTAG_TCK_CLR(void)
{
    gpio_write(PIN_SWCLK_TCK, 0U);
}

__STATIC_FORCEINLINE void PIN_CJTAG_TMSC_DIR_IN(void)
{
    gpio_set_mode(PIN_SWDIO_TMS, GPIO_INPUT_MODE);
    dap_swdio_dir(0U);
}

__STATIC_FORCEINLINE void PIN_CJTAG_TMSC_DIR_OUT(void)
{
    dap_swdio_dir(1U);
    gpio_set_mode(PIN_SWDIO_TMS, GPIO_OUTPUT_MODE);
}

__STATIC_FORCEINLINE uint32_t PIN_CJTAG_TMSC_IN(void)
{
    return gpio_read(PIN_SWDIO_TMS);
}

__STATIC_FORCEINLINE void PIN_CJTAG_TMSC_SET(void)
{
    gpio_write(PIN_SWDIO_TMS, 1U);
}

__STATIC_FORCEINLINE void PIN_CJTAG_TMSC_CLR(void)
{
    gpio_write(PIN_SWDIO_TMS, 0U);
}

__STATIC_FORCEINLINE void PIN_CJTAG_TMSC_OUT(uint32_t bit)
{
    gpio_write(PIN_SWDIO_TMS, bit & 1U);
}

__STATIC_FORCEINLINE void PIN_CJTAG_TMSC_OUT_TOGGLE(void)
{
    gpio_write(PIN_SWDIO_TMS, gpio_read(PIN_SWDIO_TMS) ^ 1U);
}

void CJTAG_write_escape_seq(uint32_t num_toggle);
void CJTAG_write_tmsc(uint32_t data, uint32_t num_bits);
void CJTAG_zero_bit_DR_scans(void);
void CJTAG_lock_zbs(void);
void CJTAG_set_cmd_level(uint8_t level);
void CJTAG_write_TAP7_cmd_param(uint8_t cmd, uint8_t param);
void CJTAG_write_OScan1(uint32_t TMSData, uint32_t TDIData, uint32_t NumBits);
void CJTAG_standard_connect_seq(void);
void CJTAG_short_connect_seq(void);
void CJTAG_write_OScan1_cmd_param(uint8_t cmd, uint8_t param);
#endif /* CJTAG_DP_H_ */
