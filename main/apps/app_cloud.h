/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "app.h"
#include "cloud_sync.h"
void app_device_settings_request_onedrive_config(void);
bool app_device_settings_onedrive_requested(void);
void app_device_settings_request_cloud_config(void);
bool app_device_settings_cloud_requested(void);

typedef struct {
    char path[sizeof(((cloud_config_t *)0)->folder)];
    unsigned page;
    cloud_service_t service;
    bool requested;
} cloud_folder_picker_t;

typedef enum {
    CLOUD_FOLDER_PICKER_IGNORED,
    CLOUD_FOLDER_PICKER_REDRAW,
    CLOUD_FOLDER_PICKER_CLOSE,
} cloud_folder_picker_result_t;

void cloud_folder_picker_open(cloud_folder_picker_t *picker, cloud_service_t service);
void cloud_folder_picker_draw(const cloud_folder_picker_t *picker, uint8_t *fb);
app_redraw_t cloud_folder_picker_turn(cloud_folder_picker_t *picker, int direction);
cloud_folder_picker_result_t cloud_folder_picker_tap(cloud_folder_picker_t *picker, app_ctx_t *ctx, int x, int y);
