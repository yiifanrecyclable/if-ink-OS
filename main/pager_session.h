/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>

#ifdef IFINK_BLE_PAGER
#include "read_pico_ble_pager.h"
#define pager_radio_idle() read_pico_ble_pager_quiesce()
#else
#define pager_radio_idle() true
#endif
