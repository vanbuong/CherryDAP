/* USB side of the HID configuration channel, see hid_comm.h */
#include <string.h>
#include "hid_comm.h"
#include "dap_main.h"
#include "target_ctrl.h"
#include "uf2_update.h"
#include "esp_timer.h"

#define REPORT_ID_IN 0x02

/* Give the host time to fetch the answer before the probe disappears from the bus */
#define ACTION_DELAY_US (100 * 1000)

static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_out_buf[HID_PACKET_SIZE];
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t s_in_buf[HID_PACKET_SIZE];

static volatile bool s_request_ready; /* s_out_buf holds a request */
static volatile bool s_answer_busy;   /* the host has not fetched the last answer yet */

static hid_action_t s_action;
static int64_t s_action_at;

void hid_custom_notify_handler(uint8_t busid, uint8_t event, void *arg)
{
    (void)arg;

    switch (event) {
        case USBD_EVENT_RESET:
            s_request_ready = false;
            s_answer_busy = false;
            break;
        case USBD_EVENT_CONFIGURED:
            usbd_ep_start_read(busid, HID_OUT_EP, s_out_buf, HID_PACKET_SIZE);
            break;
        default:
            break;
    }
}

void usbd_hid_custom_in_callback(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
    (void)busid;
    (void)ep;
    (void)nbytes;
    s_answer_busy = false;
}

void usbd_hid_custom_out_callback(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
    (void)busid;
    (void)ep;
    if (nbytes < HID_PACKET_SIZE) {
        s_out_buf[nbytes] = 0; /* short report: hide the rest of the previous one */
    }
    s_request_ready = true;
}

void hid_comm_handle(void)
{
    if (s_action != HID_ACTION_NONE && esp_timer_get_time() >= s_action_at) {
        if (s_action == HID_ACTION_UF2_UPDATE) {
            uf2_update_request(UF2_REASON_HOST);
        } else {
            system_enter_download_mode();
        }
    }

    if (!s_request_ready || s_answer_busy) {
        return;
    }

    /* byte 0 is the report ID */
    memset(s_in_buf, 0, sizeof(s_in_buf));
    s_in_buf[0] = REPORT_ID_IN;
    hid_action_t action = hid_comm_process((const char *)&s_out_buf[1], HID_PACKET_SIZE - 1,
                                           (char *)&s_in_buf[1], HID_PACKET_SIZE - 1);

    s_request_ready = false;
    s_answer_busy = true;
    usbd_ep_start_write(0, HID_IN_EP, s_in_buf, HID_PACKET_SIZE);
    usbd_ep_start_read(0, HID_OUT_EP, s_out_buf, HID_PACKET_SIZE);

    if (action != HID_ACTION_NONE) {
        s_action = action;
        s_action_at = esp_timer_get_time() + ACTION_DELAY_US;
    }
}
