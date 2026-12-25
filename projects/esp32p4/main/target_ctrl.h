#pragma once
/*
 * Target control: reset methods (HSLink-Pro "nrst", "por", "arm_swd_soft") and target power.
 * Requests may come from any task (button, console); they are executed by target_ctrl_handle()
 * in the DAP main loop, so they never interleave with a debugger transfer on the SWD/JTAG pins.
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void target_ctrl_init(void);

/* Run the reset methods enabled in g_settings.reset_mask (or the given mask, if not 0) */
void target_request_reset(uint8_t mask);

/* Switch target power (needs the "power" pin); takes effect immediately */
void target_set_power(bool on);
bool target_get_power(void);
bool target_has_power_pin(void);

/* Call from the DAP main loop */
void target_ctrl_handle(void);

/* Reboot the probe into the ESP32-P4 ROM download mode (USB Serial/JTAG port), for flashing */
void system_enter_download_mode(void);

#ifdef __cplusplus
}
#endif
