/*
 * Project-level additions to CherryUSB's ESP-IDF usb_config.h.
 *
 * The CherryUSB component already ships osal/idf/usb_config.h with the ESP32-P4 port settings
 * (high-speed OTG at ESP_USB_HS0_BASE, UTMI PHY, D-cache line alignment). The component itself
 * is always compiled with that file, so include it here as well: this project and the
 * component then share exactly the same configuration. Only project macros are added below.
 */
#pragma once

#include "osal/idf/usb_config.h"

#ifndef CONFIG_USB_HS
#error "ESP32-P4 project expects CherryUSB to run the high-speed OTG controller"
#endif

#define USBD_VID           0x0D28
#define USBD_PID           0x0204

/*
 * HID configuration channel (hid_comm.c). CherryDAP's default endpoints 0x88/0x09 do not fit: IN
 * endpoint n uses TX FIFO n and the ESP32-P4 high-speed controller has TX FIFOs 0..7 only. EP2 IN is
 * free and has a 512-byte FIFO in CherryUSB's ESP32-P4 layout, so the 1024-byte reports are sent as
 * two 512-byte packets.
 */
#define CONFIG_CHERRYDAP_USE_CUSTOM_HID 1
#define HID_IN_EP  0x82
#define HID_OUT_EP 0x06
#define HID_EP_MPS 512
