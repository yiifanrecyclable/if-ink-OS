/* SPDX-License-Identifier: Apache-2.0
 * 中文：为正式设置页模拟可交互的翻页器，只使用宿主模拟存储。
 * English: Drive the production UI with a virtual pager backed by preview storage.
 */
#include "ble_pager_preview.h"

#include <stdlib.h>
#include <string.h>

#include "nvs.h"
#include "pager_hid.h"

static const read_pico_ble_pager_device_t demo = {
    .name = "Free2-M", .address = {0x02, 0x42, 0x53, 0x00, 0x00, 0x02}, .rssi = -51,
};

typedef struct {
    uint32_t keymap[3];
    uint8_t enabled, connected, remembered, reversed;
} preview_preferences_t;

static read_pico_ble_pager_status_t status;
static bool initialized;
static int64_t now_ms, due_ms;

bool read_pico_ble_pager_quiesce(void) {
    return true;
}

static esp_err_t save_status(void) {
    const preview_preferences_t prefs = {
        .keymap = {status.keymap[0], status.keymap[1], status.keymap[2]},
        .enabled = status.enabled, .connected = status.connected,
        .remembered = status.remembered, .reversed = status.reversed,
    };
    nvs_handle_t handle;
    esp_err_t result = nvs_open("sim_ble", NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = nvs_set_blob(handle, "pager", &prefs, sizeof(prefs));
        if (result == ESP_OK) result = nvs_commit(handle);
        nvs_close(handle);
    }
    status.error = result;
    ++status.revision;
    return result;
}

esp_err_t read_pico_ble_pager_init(void) {
    if (initialized) return ESP_OK;
    initialized = true;
    preview_preferences_t prefs = {0};
    size_t size = sizeof(prefs);
    nvs_handle_t handle;
    bool loaded = false;
    if (nvs_open("sim_ble", NVS_READONLY, &handle) == ESP_OK) {
        loaded = nvs_get_blob(handle, "pager", &prefs, &size) == ESP_OK && size == sizeof(prefs);
        nvs_close(handle);
    }
    if (!loaded) {
        bool linked = getenv("PICO_SIM_BLE_PAGER_LINKED") != NULL;
        prefs = (preview_preferences_t){.enabled = linked, .connected = linked, .remembered = linked};
    }
    status.ready = status.enabled = prefs.enabled;
    status.remembered = prefs.remembered;
    status.connected = status.enabled && status.remembered && prefs.connected;
    status.reversed = prefs.reversed;
    memcpy(status.keymap, prefs.keymap, sizeof(status.keymap));
    if (status.remembered) strcpy(status.name, demo.name);
    return ESP_OK;
}

void read_pico_ble_pager_get_status(read_pico_ble_pager_status_t *out) {
    *out = status;
}

size_t read_pico_ble_pager_get_devices(read_pico_ble_pager_device_t *out, size_t capacity) {
    if (!capacity || !status.device_count) return 0;
    out[0] = demo;
    return 1;
}

esp_err_t read_pico_ble_pager_set_enabled(bool enabled) {
    status.ready = status.enabled = enabled;
    status.connected = enabled && status.remembered;
    status.connecting = status.scanning = false;
    status.device_count = status.learning = 0;
    status.last_key = status.input_reports = 0;
    return save_status();
}

esp_err_t read_pico_ble_pager_set_reversed(bool reversed) {
    status.reversed = reversed;
    return save_status();
}

esp_err_t read_pico_ble_pager_scan(void) {
    if (!status.enabled || status.remembered) return ESP_ERR_INVALID_STATE;
    status.scanning = true;
    status.device_count = 0;
    status.error = ESP_OK;
    due_ms = now_ms + 900;
    ++status.revision;
    return ESP_OK;
}

static esp_err_t connect_preview(void) {
    if (!status.enabled) return ESP_ERR_INVALID_STATE;
    status.connecting = true;
    status.scanning = false;
    status.device_count = 0;
    status.error = ESP_OK;
    due_ms = now_ms + 900;
    ++status.revision;
    return ESP_OK;
}

esp_err_t read_pico_ble_pager_connect(const read_pico_ble_pager_device_t *device) {
    if (!device || !status.device_count ||
        memcmp(device->address, demo.address, sizeof(demo.address)) != 0) return ESP_ERR_INVALID_ARG;
    return connect_preview();
}

esp_err_t read_pico_ble_pager_reconnect(void) {
    return status.remembered ? connect_preview() : ESP_ERR_INVALID_STATE;
}

esp_err_t read_pico_ble_pager_disconnect(void) {
    status.connected = status.connecting = false;
    status.learning = 0;
    status.last_key = status.input_reports = 0;
    return save_status();
}

esp_err_t read_pico_ble_pager_forget(void) {
    status.remembered = false;
    status.name[0] = '\0';
    memset(status.keymap, 0, sizeof(status.keymap));
    return read_pico_ble_pager_disconnect();
}

void read_pico_ble_pager_learn_key(uint8_t slot) {
    status.learning = status.connected && slot <= 3 ? slot : 0;
    ++status.revision;
}

esp_err_t read_pico_ble_pager_reset_keys(void) {
    memset(status.keymap, 0, sizeof(status.keymap));
    status.learning = 0;
    return save_status();
}

void simulator_ble_pager_tick(int64_t time_ms) {
    now_ms = time_ms;
    if (now_ms < due_ms) return;
    if (status.scanning) {
        status.scanning = false;
        status.device_count = 1;
        ++status.revision;
    } else if (status.connecting) {
        status.connecting = false;
        status.connected = status.remembered = true;
        strcpy(status.name, demo.name);
        (void)save_status();
    }
}

int simulator_ble_pager_press(unsigned button, bool reader_accepts_input) {
    if (!status.connected || button > 1) return 0;
    uint32_t key = UINT32_C(0x000C0000) | (button == 0 ? 0xEA : 0xE9);
    status.last_key = key;
    if (status.input_reports < UINT16_MAX) ++status.input_reports;
    ++status.revision;
    if (status.learning) {
        for (unsigned i = 0; i < 3; ++i) {
            if (status.keymap[i] == key) status.keymap[i] = 0;
        }
        status.keymap[status.learning - 1] = key;
        status.learning = 0;
        (void)save_status();
        return 0;
    }
    if (!reader_accepts_input) return 0;
    const int actions[] = {-1, 2, 1};
    for (unsigned i = 0; i < 3; ++i) {
        if (status.keymap[i] == key) return actions[i];
    }
    int direction = pager_hid_default_direction(key);
    return status.reversed ? -direction : direction;
}
