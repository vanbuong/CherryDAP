#pragma once
/*
 * Configuration over the custom HID interface, same protocol as HSLink-Pro: the host sends a JSON
 * object with a "name" in output report 1, the probe answers with JSON in input report 2.
 */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    HID_ACTION_NONE = 0,
    HID_ACTION_UF2_UPDATE, /* "upgrade", "entry_hslink_bl" */
    HID_ACTION_ROM_DOWNLOAD, /* "entry_sys_bl" */
} hid_action_t;

/* Execute one JSON request and write the answer (NUL terminated) to res. Returns what to do once the
 * answer has been sent. */
hid_action_t hid_comm_process(const char *req, size_t req_len, char *res, size_t res_size);

/* Call from the DAP main loop */
void hid_comm_handle(void);

#ifdef __cplusplus
}
#endif
