#pragma once
/*
 * Firmware update by drag and drop, the counterpart of HSLink-Pro's UF2 bootloader.
 *
 * On request the probe reboots into update mode: instead of the debug probe it shows up as a USB drive.
 * A .uf2 file copied to it is written to the app slot that is not running (ota_0 / ota_1), checked, and
 * booted. If the new firmware does not come up, the bootloader returns to the previous one.
 */
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UF2_REASON_NONE = 0,
    UF2_REASON_HOST,    /* HID command "upgrade" / "entry_hslink_bl" */
    UF2_REASON_CONSOLE,
    UF2_REASON_BUTTON,
    UF2_REASON_FAILED,  /* the last file was rejected, try again */
} uf2_reason_t;

/* Ask for update mode; may be called from any task, uf2_update_handle() does the reboot */
void uf2_update_request(uf2_reason_t reason);

/* Call from the DAP main loop: confirms a new firmware once it runs, executes update requests */
void uf2_update_handle(void);

/* Call once at boot: why update mode was requested before the reboot, or UF2_REASON_NONE */
uf2_reason_t uf2_update_take_request(void);

/* Run update mode, does not return */
void uf2_update_run(uf2_reason_t reason) __attribute__((noreturn));

/* True if the bootloader went back to this firmware because a newer one did not start */
bool uf2_update_was_rolled_back(void);

#ifdef __cplusplus
}
#endif
