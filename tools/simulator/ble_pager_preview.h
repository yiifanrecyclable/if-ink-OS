/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include "read_pico_ble_pager.h"

/// 推进模拟扫描和配对。/ Advance the virtual scan and pairing.
void simulator_ble_pager_tick(int64_t now_ms);

/// 输入虚拟音量键并返回已绑定的阅读操作。/ Submit a virtual volume key and return its reader action.
int simulator_ble_pager_press(unsigned button, bool reader_accepts_input);
