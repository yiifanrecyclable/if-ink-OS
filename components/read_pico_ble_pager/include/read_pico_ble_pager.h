/*
 * SPDX-FileCopyrightText: 2026 XH Lab
 * SPDX-License-Identifier: Apache-2.0
 *
 * 蓝牙低功耗 HID 翻页器；UI 只读快照及消费事件，不在蓝牙回调绘图。
 * Bluetooth LE HID page turners; UI reads snapshots and consumes queued events.
 * if-ink OS 调整连接和生命周期接口。/ if-ink OS adapts connection and lifecycle interfaces.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define READ_PICO_BLE_PAGER_MAX_DEVICES 8
#define READ_PICO_BLE_PAGER_NAME_SIZE 48

typedef struct {
    char name[READ_PICO_BLE_PAGER_NAME_SIZE]; ///< 广播名称；无名称时用 BLE HID / Advertised name or BLE HID fallback.
    uint8_t address[6]; ///< BLE 地址，供状态展示 / BLE address for display.
    uint8_t address_type; ///< BLE 地址类型 / BLE address type.
    int8_t rssi; ///< 信号强度 / Received signal strength.
} read_pico_ble_pager_device_t;

typedef struct {
    bool enabled; ///< 用户开关，关闭时不扫描 / User switch; disabled means no scanning.
    bool ready; ///< 蓝牙协议栈已就绪 / Bluetooth stack synchronized.
    bool scanning; ///< 正在扫描兼容 HID 设备 / Scanning compatible HID devices.
    bool connecting; ///< 连接、配对或发现服务中 / Connecting, pairing or discovering services.
    bool connected; ///< 可接收翻页输入 / Ready to receive page-turn input.
    bool remembered; ///< 已记住上次成功连接设备 / A successful peer is remembered.
    bool reversed; ///< 交换上一页和下一页 / Swap previous and next page.
    uint8_t device_count; ///< 当前扫描结果数 / Number of scan results.
    uint32_t revision; ///< 状态变化序号 / Status-change revision.
    int32_t error; ///< 0 成功；其余为 ESP 或 NimBLE 错误 / Zero or ESP/NimBLE error.
    uint32_t keymap[3]; ///< 按 KEY1–KEY3 排列的 HID 键；0 用默认行为。/ HID keys for KEY1–KEY3, or zero for default.
    uint32_t last_key;
    uint16_t input_reports;
    uint8_t learning; ///< 1–3 等待录入指定键，0 为未录入。/ Learning the chosen key slot, or zero.
    char name[READ_PICO_BLE_PAGER_NAME_SIZE]; ///< 当前或记住的设备名 / Connected or remembered peer name.
} read_pico_ble_pager_status_t;

/// 初始化有界队列及读取开关，不启动蓝牙栈。/ Initialize bounded queues and read the switch without starting Bluetooth.
esp_err_t read_pico_ble_pager_init(void);
/// 异步启用或关闭；首次启用才初始化蓝牙。/ Asynchronously enable/disable; initialize Bluetooth lazily.
esp_err_t read_pico_ble_pager_set_enabled(bool enabled);
/// 异步扫描 8 秒；只显示广播 HID over GATT 服务的设备。/ Scan for eight seconds; only advertised HID-over-GATT peers.
esp_err_t read_pico_ble_pager_scan(void);
/// 连接当前列表中的指定设备并配对；成功后自动记忆。/ Connect/pair a scan result; remember only on success.
esp_err_t read_pico_ble_pager_connect(const read_pico_ble_pager_device_t *device);
/// 手动重连已记住的设备。/ Reconnect the remembered device on demand.
esp_err_t read_pico_ble_pager_reconnect(void);
/// 断开且本次不自动重连，直到重新开启或手动选择。/ Disconnect and suspend reconnect until re-enabled or selected.
esp_err_t read_pico_ble_pager_disconnect(void);
/// 断开、删除保存的设备和配对信息。/ Disconnect and delete remembered peer and bond.
esp_err_t read_pico_ble_pager_forget(void);
/// 交换按键方向并保存。/ Swap page-turn direction and persist.
esp_err_t read_pico_ble_pager_set_reversed(bool reversed);
void read_pico_ble_pager_learn_key(uint8_t slot);
esp_err_t read_pico_ble_pager_reset_keys(void);
/// 复制线程安全状态快照。/ Copy a thread-safe state snapshot.
void read_pico_ble_pager_get_status(read_pico_ble_pager_status_t *status);
/// 复制扫描结果，返回实际复制数。/ Copy scan results and return the copied count.
size_t read_pico_ble_pager_get_devices(read_pico_ble_pager_device_t *devices, size_t capacity);
/// 非阻塞取事件：-1 KEY1、2 KEY2、1 KEY3、0 无事件。/ Poll logical keys: -1 KEY1, 2 KEY2, 1 KEY3, 0 none.
int read_pico_ble_pager_poll_event(void);
/// 只在阅读正文或主动配对时启用无线电。/ Activate the radio only for reading or explicit pairing.
esp_err_t read_pico_ble_pager_set_active(bool active);
/// 等待 host 与控制器停止，用于休眠、传书和 OTA。/ Wait for host and controller teardown for sleep, transfer and OTA.
bool read_pico_ble_pager_quiesce(void);
/// 由 UI 线程切换输入代次，隔离弹窗和跨页输入。/ Advance the input generation at UI boundaries.
void read_pico_ble_pager_input_enable(bool accept);

#ifdef __cplusplus
}
#endif
