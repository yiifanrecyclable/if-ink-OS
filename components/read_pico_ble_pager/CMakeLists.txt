# SPDX-License-Identifier: Apache-2.0
if("$ENV{IFINK_BLE_PAGER_COMPONENTS}" STREQUAL "ON")
    idf_component_register(SRCS "read_pico_ble_pager.c" "pager_hid.c"
                           INCLUDE_DIRS "include" PRIV_REQUIRES bt nvs_flash esp_timer)
else()
    idf_component_register()
endif()
