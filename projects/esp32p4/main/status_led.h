#pragma once
/*
 * Optional WS2812 status LED (settings: pin led, led_enable, led_brightness), same colours as HSLink-Pro:
 *   firmware update mode = rainbow, idle = slow blue/pink/white fade, debugger connected = green, target running = breathing blue.
 */
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void status_led_init(void);
void status_led_set_connected(bool on);
void status_led_set_running(bool on);
/* Firmware update mode: rainbow */
void status_led_set_update_mode(void);
/* Call from the main loop; refreshes the LED only when the state changed */
void status_led_handle(void);

#ifdef __cplusplus
}
#endif
