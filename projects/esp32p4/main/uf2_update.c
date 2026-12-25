#include <stdatomic.h>
#include <string.h>
#include "uf2_update.h"
#include "bootuf2.h"
#include "status_led.h"
#include "usbd_core.h"
#include "usbd_msc.h"
#include "dap_main.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "uf2";

/* A new firmware counts as good after running this long; a crash or watchdog reset before that makes the
 * bootloader return to the previous firmware */
#define CONFIRM_AFTER_US (2 * 1000 * 1000)

#define REQUEST_MAGIC 0x55463250U

/* Survives esp_restart(), random after power-on: hence the magic */
static RTC_NOINIT_ATTR struct {
    uint32_t magic;
    uint32_t reason;
} s_boot_request;

static atomic_int s_request;

/* ---- request, confirm ---- */

static void reboot_into_update_mode(uf2_reason_t reason)
{
    s_boot_request.reason = reason;
    s_boot_request.magic = REQUEST_MAGIC;
    esp_restart();
}

static void confirm_firmware(void)
{
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGI(TAG, "new firmware is running, keeping it");
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_ota_mark_app_valid_cancel_rollback());
    }
}

void uf2_update_request(uf2_reason_t reason)
{
    atomic_store(&s_request, reason);
}

void uf2_update_handle(void)
{
    static bool confirmed;
    int request = atomic_load(&s_request);

    if (!confirmed && (request != UF2_REASON_NONE || esp_timer_get_time() > CONFIRM_AFTER_US)) {
        confirmed = true;
        confirm_firmware();
    }
    if (request != UF2_REASON_NONE) {
        reboot_into_update_mode((uf2_reason_t)request);
    }
}

uf2_reason_t uf2_update_take_request(void)
{
    uf2_reason_t reason = UF2_REASON_NONE;
    if (s_boot_request.magic == REQUEST_MAGIC && esp_reset_reason() == ESP_RST_SW) {
        reason = (uf2_reason_t)s_boot_request.reason;
    }
    s_boot_request.magic = 0;
    return reason;
}

bool uf2_update_was_rolled_back(void)
{
    return esp_ota_get_last_invalid_partition() != NULL;
}

/* ---- flash ---- */

static const esp_partition_t *s_slot;
static uint8_t s_erased[CONFIG_BOOTUF2_FLASHMAX / 4096 / 8]; /* one bit per 4 KB sector */

int bootuf2_flash_write(uint32_t address, const uint8_t *data, size_t size)
{
    if (s_slot == NULL || address > s_slot->size || size > s_slot->size - address || size == 0) {
        return ESP_ERR_INVALID_SIZE;
    }

    /* the host may send the file in any order: erase every sector when it is touched first */
    for (uint32_t sector = address / 4096; sector <= (address + size - 1) / 4096; sector++) {
        if (s_erased[sector / 8] & (1U << (sector % 8))) {
            continue;
        }
        esp_err_t err = esp_partition_erase_range(s_slot, sector * 4096, 4096);
        if (err != ESP_OK) {
            return err;
        }
        s_erased[sector / 8] |= 1U << (sector % 8);
    }
    return esp_partition_write(s_slot, address, data, size);
}

/* ---- USB drive ---- */

#define UF2_MSC_IN_EP  0x81
#define UF2_MSC_OUT_EP 0x02

#define UF2_CONFIG_SIZE (9 + MSC_DESCRIPTOR_LEN)

/* CherryUSB's VID/PID for its MSC examples: not the probe's, so that the host does not mix up drivers */
static const uint8_t device_descriptor[] = {
    USB_DEVICE_DESCRIPTOR_INIT(USB_2_0, 0x00, 0x00, 0x00, 0xFFFF, 0xFFFF, 0x0200, 0x01),
};
static const uint8_t config_descriptor_hs[] = {
    USB_CONFIG_DESCRIPTOR_INIT(UF2_CONFIG_SIZE, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, UF2_MSC_OUT_EP, UF2_MSC_IN_EP, 512, 0x02),
};
static const uint8_t config_descriptor_fs[] = {
    USB_CONFIG_DESCRIPTOR_INIT(UF2_CONFIG_SIZE, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, UF2_MSC_OUT_EP, UF2_MSC_IN_EP, 64, 0x02),
};
static const uint8_t other_speed_descriptor_hs[] = {
    USB_OTHER_SPEED_CONFIG_DESCRIPTOR_INIT(UF2_CONFIG_SIZE, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, UF2_MSC_OUT_EP, UF2_MSC_IN_EP, 64, 0x02),
};
static const uint8_t other_speed_descriptor_fs[] = {
    USB_OTHER_SPEED_CONFIG_DESCRIPTOR_INIT(UF2_CONFIG_SIZE, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, UF2_MSC_OUT_EP, UF2_MSC_IN_EP, 512, 0x02),
};
static const uint8_t device_quality_descriptor[] = {
    USB_DEVICE_QUALIFIER_DESCRIPTOR_INIT(USB_2_0, 0x00, 0x00, 0x00, 0x01),
};

static const uint8_t *device_descriptor_cb(uint8_t speed)
{
    (void)speed;
    return device_descriptor;
}

static const uint8_t *config_descriptor_cb(uint8_t speed)
{
    return speed == USB_SPEED_HIGH ? config_descriptor_hs : config_descriptor_fs;
}

static const uint8_t *device_quality_descriptor_cb(uint8_t speed)
{
    (void)speed;
    return device_quality_descriptor;
}

static const uint8_t *other_speed_descriptor_cb(uint8_t speed)
{
    return speed == USB_SPEED_HIGH ? other_speed_descriptor_hs : other_speed_descriptor_fs;
}

static const char *string_descriptor_cb(uint8_t speed, uint8_t index)
{
    static const char langid[] = { 0x09, 0x04 };
    (void)speed;
    switch (index) {
        case 0:
            return langid;
        case 1:
            return "CherryUSB";
        case 2:
            return "CherryDAP UF2";
        case 3:
            return serial_number_dynamic;
        default:
            return NULL;
    }
}

static const struct usb_descriptor uf2_descriptor = {
    .device_descriptor_callback = device_descriptor_cb,
    .config_descriptor_callback = config_descriptor_cb,
    .device_quality_descriptor_callback = device_quality_descriptor_cb,
    .other_speed_descriptor_callback = other_speed_descriptor_cb,
    .string_descriptor_callback = string_descriptor_cb,
};

static void usb_event_handler(uint8_t busid, uint8_t event)
{
    (void)busid;
    (void)event;
}

/* Called from CherryUSB's MSC thread (CONFIG_USBDEV_MSC_THREAD), so flash access is fine here */
void usbd_msc_get_cap(uint8_t busid, uint8_t lun, uint32_t *block_num, uint32_t *block_size)
{
    (void)busid;
    (void)lun;
    *block_num = bootuf2_get_sector_count();
    *block_size = bootuf2_get_sector_size();
}

int usbd_msc_sector_read(uint8_t busid, uint8_t lun, uint32_t sector, uint8_t *buffer, uint32_t length)
{
    (void)busid;
    (void)lun;
    return boot2uf2_read_sector(sector, buffer, length / bootuf2_get_sector_size());
}

int usbd_msc_sector_write(uint8_t busid, uint8_t lun, uint32_t sector, uint8_t *buffer, uint32_t length)
{
    (void)busid;
    (void)lun;
    return bootuf2_write_sector(sector, buffer, length / bootuf2_get_sector_size());
}

/* ---- update mode ---- */

static const char *reason_text(uf2_reason_t reason)
{
    switch (reason) {
        case UF2_REASON_HOST:
            return "requested by the host";
        case UF2_REASON_CONSOLE:
            return "requested on the console";
        case UF2_REASON_BUTTON:
            return "button";
        case UF2_REASON_FAILED:
            return "THE LAST FILE WAS REJECTED, the old firmware is unchanged";
        default:
            return "unknown";
    }
}

static void wait_ms(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 10) {
        status_led_handle();
        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void uf2_update_run(uf2_reason_t reason)
{
    static struct usbd_interface msc_intf;

    confirm_firmware();

    s_slot = esp_ota_get_next_update_partition(NULL);
    ESP_LOGW(TAG, "update mode (%s), writing to %s", reason_text(reason), s_slot ? s_slot->label : "nothing");

    status_led_set_update_mode();
    bootuf2_init(esp_app_get_description()->version, reason_text(reason));

    usbd_desc_register(0, &uf2_descriptor);
    usbd_add_interface(0, usbd_msc_init_intf(0, &msc_intf, UF2_MSC_OUT_EP, UF2_MSC_IN_EP));
    usbd_initialize(0, ESP_USBD_BASE, usb_event_handler);

    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    while (!bootuf2_has_error() && !bootuf2_is_write_done()) {
        wait_ms(20);
    }

    /* let the host finish writing the directory entry before the drive disappears */
    wait_ms(1000);

    /* esp_ota_set_boot_partition() checks chip type, checksum and hash of the image first */
    esp_err_t err = bootuf2_has_error() ? ESP_FAIL : esp_ota_set_boot_partition(s_slot);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "update rejected (%s), old firmware is unchanged", esp_err_to_name(err));
        reboot_into_update_mode(UF2_REASON_FAILED);
    }
    ESP_LOGI(TAG, "update complete, restarting");
    esp_restart();
    while (1) {
    }
}
