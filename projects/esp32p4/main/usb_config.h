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
