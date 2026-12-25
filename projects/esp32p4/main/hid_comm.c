#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hid_comm.h"
#include "settings.h"
#include "target_ctrl.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"

#define MODEL_NAME "CherryDAP-ESP32P4"

static const char *const reset_names[] = {
    [RESET_NRST] = "nrst",
    [RESET_POR] = "por",
    [RESET_ARM_SWD_SOFT] = "arm_swd_soft",
};

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

/* Serialize and free obj */
static void write_json(cJSON *obj, char *res, size_t res_size)
{
    if (obj == NULL || !cJSON_PrintPreallocated(obj, res, (int)res_size, false)) {
        snprintf(res, res_size, "{\"status\":\"failed\",\"message\":\"out of memory\"}");
    }
    cJSON_Delete(obj);
}

static void write_status(bool ok, const char *message, char *res, size_t res_size)
{
    cJSON *obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "status", ok ? "success" : "failed");
    cJSON_AddStringToObject(obj, "message", message);
    write_json(obj, res, res_size);
}

static void write_save_result(const dap_settings_t *next, char *res, size_t res_size)
{
    bool ok = settings_save(next) == ESP_OK;
    write_status(ok, ok ? "" : "saving to NVS failed", res, res_size);
}

static hid_action_t cmd_hello(const cJSON *root, char *res, size_t res_size)
{
    (void)root;
    char serial[SETTINGS_SERIAL_MAX_LEN + 1];
    char bootloader[16] = "unknown";
    esp_bootloader_desc_t bl;
    dap_settings_t cfg;

    settings_get_serial(serial);
    settings_get_saved(&cfg);
    if (esp_ota_get_bootloader_description(NULL, &bl) == ESP_OK) {
        snprintf(bootloader, sizeof(bootloader), "%lu.0.0", (unsigned long)bl.version);
    }

    cJSON *obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "serial", serial);
    cJSON_AddStringToObject(obj, "model", MODEL_NAME);
    cJSON_AddStringToObject(obj, "version", esp_app_get_description()->version);
    cJSON_AddStringToObject(obj, "bootloader", bootloader);
    cJSON_AddStringToObject(obj, "hardware", cfg.hw_ver[0] ? cfg.hw_ver : "unknown");
    cJSON_AddStringToObject(obj, "nickname", cfg.nickname);
    write_json(obj, res, res_size);
    return HID_ACTION_NONE;
}

static hid_action_t cmd_get_setting(const cJSON *root, char *res, size_t res_size)
{
    (void)root;
    dap_settings_t cfg;
    settings_get_saved(&cfg);

    cJSON *obj = cJSON_CreateObject();
    /* boost, port modes, vref and port_on describe HSLink-Pro hardware: report their fixed equivalent */
    cJSON_AddBoolToObject(obj, "boost", false);
    cJSON_AddStringToObject(obj, "swd_port_mode", "gpio");
    cJSON_AddStringToObject(obj, "jtag_port_mode", "gpio");
    cJSON_AddBoolToObject(obj, "jtag_single_bit_mode", true);
    cJSON *power = cJSON_AddObjectToObject(obj, "power");
    cJSON_AddNumberToObject(power, "vref", 3.3);
    cJSON_AddBoolToObject(power, "power_on", cfg.power_on);
    cJSON_AddBoolToObject(power, "port_on", true);
    cJSON *reset = cJSON_AddArrayToObject(obj, "reset");
    for (size_t i = 0; i < COUNT_OF(reset_names); i++) {
        if (cfg.reset_mask & (1U << i)) {
            cJSON_AddItemToArray(reset, cJSON_CreateString(reset_names[i]));
        }
    }
    cJSON_AddBoolToObject(obj, "led", cfg.led_enable);
    cJSON_AddNumberToObject(obj, "led_brightness", cfg.led_brightness);
    cJSON_AddBoolToObject(obj, "jtag_20pin_compatible", false);
    write_json(obj, res, res_size);
    return HID_ACTION_NONE;
}

/* Fields that are missing keep their value; fields for hardware this board does not have are ignored */
static hid_action_t cmd_settings(const cJSON *root, char *res, size_t res_size)
{
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsObject(data)) {
        write_status(false, "data not found", res, res_size);
        return HID_ACTION_NONE;
    }

    dap_settings_t next;
    settings_get_saved(&next);
    const char *error = NULL;

    const cJSON *power_on = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(data, "power"), "power_on");
    if (power_on != NULL) {
        if (cJSON_IsBool(power_on)) {
            next.power_on = cJSON_IsTrue(power_on);
        } else {
            error = "power_on is not a bool";
        }
    }

    const cJSON *reset = cJSON_GetObjectItemCaseSensitive(data, "reset");
    if (reset != NULL) {
        if (cJSON_IsArray(reset)) {
            next.reset_mask = 0;
            const cJSON *item;
            cJSON_ArrayForEach(item, reset) {
                size_t i = 0;
                while (i < COUNT_OF(reset_names) && !(cJSON_IsString(item) && strcmp(item->valuestring, reset_names[i]) == 0)) {
                    i++;
                }
                if (i < COUNT_OF(reset_names)) {
                    next.reset_mask |= (uint8_t)(1U << i);
                } else {
                    error = "unknown reset method";
                }
            }
        } else {
            error = "reset is not an array";
        }
    }

    const cJSON *led = cJSON_GetObjectItemCaseSensitive(data, "led");
    if (led != NULL) {
        if (cJSON_IsBool(led)) {
            next.led_enable = cJSON_IsTrue(led);
        } else {
            error = "led is not a bool";
        }
    }

    const cJSON *brightness = cJSON_GetObjectItemCaseSensitive(data, "led_brightness");
    if (brightness != NULL) {
        if (cJSON_IsNumber(brightness) && brightness->valuedouble >= 0 && brightness->valuedouble <= 100) {
            next.led_brightness = (uint8_t)brightness->valuedouble;
        } else {
            error = "led_brightness must be 0..100";
        }
    }

    if (error != NULL) {
        write_status(false, error, res, res_size);
        return HID_ACTION_NONE;
    }
    write_save_result(&next, res, res_size);
    /* HSLink-Pro switches target power right away, not only at the next boot */
    if (power_on != NULL && target_has_power_pin()) {
        target_set_power(next.power_on);
    }
    return HID_ACTION_NONE;
}

static hid_action_t cmd_set_nickname(const cJSON *root, char *res, size_t res_size)
{
    const cJSON *nickname = cJSON_GetObjectItemCaseSensitive(root, "nickname");
    if (!cJSON_IsString(nickname)) {
        write_status(false, "nickname not found", res, res_size);
        return HID_ACTION_NONE;
    }

    dap_settings_t next;
    settings_get_saved(&next);
    if (nickname->valuestring[0] == '\0') {
        next.nickname[0] = '\0';
    } else if (settings_text_is_valid(nickname->valuestring, SETTINGS_NICKNAME_MAX_LEN, true)) {
        strcpy(next.nickname, nickname->valuestring);
    } else {
        write_status(false, "nickname must be up to 32 ASCII characters", res, res_size);
        return HID_ACTION_NONE;
    }
    write_save_result(&next, res, res_size);
    return HID_ACTION_NONE;
}

static hid_action_t cmd_set_hw_ver(const cJSON *root, char *res, size_t res_size)
{
    const cJSON *hw_ver = cJSON_GetObjectItemCaseSensitive(root, "hw_ver");
    if (!cJSON_IsString(hw_ver)) {
        write_status(false, "hw_ver not found", res, res_size);
        return HID_ACTION_NONE;
    }

    unsigned major, minor, patch;
    char tail;
    if (sscanf(hw_ver->valuestring, "%3u.%3u.%3u%c", &major, &minor, &patch, &tail) != 3 ||
        major > 255 || minor > 255 || patch > 255) {
        write_status(false, "hw_ver must be x.y.z", res, res_size);
        return HID_ACTION_NONE;
    }

    dap_settings_t next;
    settings_get_saved(&next);
    snprintf(next.hw_ver, sizeof(next.hw_ver), "%u.%u.%u", major & 0xFFU, minor & 0xFFU, patch & 0xFFU);
    write_save_result(&next, res, res_size);
    return HID_ACTION_NONE;
}

static hid_action_t cmd_uf2_update(const cJSON *root, char *res, size_t res_size)
{
    (void)root;
    write_status(true, "", res, res_size);
    return HID_ACTION_UF2_UPDATE;
}

static hid_action_t cmd_rom_download(const cJSON *root, char *res, size_t res_size)
{
    (void)root;
    write_status(true, "", res, res_size);
    return HID_ACTION_ROM_DOWNLOAD;
}

/* HSLink-Pro's erase_bl_b, write_bl_b and upgrade_bl (replace the bootloader) are left out: the
 * ESP32-P4 bootloader never needs an update for new firmware, and the ROM can always reflash it. */
static const struct {
    const char *name;
    hid_action_t (*func)(const cJSON *root, char *res, size_t res_size);
} commands[] = {
    { "Hello", cmd_hello },
    { "settings", cmd_settings },
    { "get_setting", cmd_get_setting },
    { "set_nickname", cmd_set_nickname },
    { "set_hw_ver", cmd_set_hw_ver },
    { "upgrade", cmd_uf2_update },
    { "entry_hslink_bl", cmd_uf2_update },
    { "entry_sys_bl", cmd_rom_download },
};

hid_action_t hid_comm_process(const char *req, size_t req_len, char *res, size_t res_size)
{
    hid_action_t action = HID_ACTION_NONE;
    cJSON *root = cJSON_ParseWithLength(req, strnlen(req, req_len));
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");

    if (!cJSON_IsString(name)) {
        snprintf(res, res_size, "parse error!\n");
    } else {
        size_t i = 0;
        while (i < COUNT_OF(commands) && strcmp(name->valuestring, commands[i].name) != 0) {
            i++;
        }
        if (i < COUNT_OF(commands)) {
            action = commands[i].func(root, res, res_size);
        } else {
            snprintf(res, res_size, "command %.64s not found!\n", name->valuestring);
        }
    }
    cJSON_Delete(root);
    return action;
}
