/* SPDX-License-Identifier: Apache-2.0
 * 中文：真实网络由Python只读客户端执行；原生共用页面读取快照并输出用户命令。
 * English: Python owns real read-only networking; production UI consumes snapshots and emits user commands.
 */
#include "cloud_sync.h"
#include "cloud_dav.h"
#include "onedrive.h"
#include "cJSON.h"
#include "ui_i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static cloud_status_t preview_cloud, preview_onedrive;
static cloud_service_t preview_service;
static bool preview_onedrive_linked;
static char preview_onedrive_folder[ONEDRIVE_PATH_MAX];
static const cloud_entry_t preview_onedrive_folders[] = {
    {.href = "PicoBox", .name = "PicoBox", .selectable = true},
    {.href = "Reading", .name = "Reading", .selectable = true},
};
static const cloud_entry_t preview_onedrive_subfolders[] = {
    {.href = "Inbox", .name = "Inbox", .selectable = true},
};
static const cloud_entry_t preview_onedrive_files[] = {
    {.href = "Reading sample.md", .name = "Reading sample.md", .filename = "Reading sample.md", .bytes = 4096, .selectable = true},
};
static const cloud_entry_t *preview_onedrive_entries;
static bool preview_onedrive_selected;
bool onedrive_available(void){return true;}
bool onedrive_linked(void){return preview_onedrive_linked;}
void onedrive_folder(char folder[ONEDRIVE_PATH_MAX]){strcpy(folder,preview_onedrive_folder);}
esp_err_t onedrive_save_folder(const char *folder){strcpy(preview_onedrive_folder,folder);return ESP_OK;}
esp_err_t onedrive_unlink(void){preview_onedrive_linked=false;preview_onedrive_folder[0]=0;return ESP_OK;}
void cloud_use_service(cloud_service_t service){
    preview_service=service;
    if(service==CLOUD_ONEDRIVE)
        preview_onedrive=(cloud_status_t){.configured=preview_onedrive_linked};
}
esp_err_t cloud_onedrive_authorize(void){
    preview_onedrive.busy=true;
    strcpy(preview_onedrive.auth_code,"DEMO1234");
    strcpy(preview_onedrive.auth_site,"microsoft.com/devicelogin");
    ++preview_onedrive.revision;
    return ESP_OK;
}
esp_err_t cloud_onedrive_browse(const char *folder) {
    if (!preview_onedrive_linked) return ESP_ERR_NOT_FOUND;
    preview_onedrive.folders_ready = true;
    preview_onedrive_entries = *folder ? preview_onedrive_subfolders : preview_onedrive_folders;
    preview_onedrive.count = !*folder ? 2 : !strcmp(folder, "Reading") ? 1 : 0;
    return ESP_OK;
}
static const cloud_entry_t preview_nutstore_subfolders[] = {
    {.href = "Inbox", .name = "Inbox", .selectable = true},
};
static const cloud_entry_t *preview_nutstore_folders;
static cloud_status_t preview_nutstore_browse;
static bool preview_nutstore_picker, preview_nutstore_request_open, live_nutstore_picker;
static char preview_folder_names[CLOUD_DAV_ENTRY_MAX][ONEDRIVE_PATH_MAX];
int simulator_cloud_command, simulator_cloud_index=-1, simulator_cloud_page;
char simulator_cloud_folder_path[ONEDRIVE_PATH_MAX];
bool simulator_cloud_folder_picker;

esp_err_t cloud_nutstore_browse(const char *folder) {
    preview_nutstore_picker = true;
    if (live_nutstore_picker && !getenv("PICO_SIM_NUTSTORE_FOLDERS")) {
        if (!preview_cloud.configured) {
            strcpy(preview_nutstore_browse.message, "请在设置中配置坚果云账号和应用密码");
            return ESP_ERR_NOT_FOUND;
        }
        snprintf(simulator_cloud_folder_path, sizeof(simulator_cloud_folder_path), "%s", folder);
        simulator_cloud_command = 7;
        preview_nutstore_browse.busy = true;
        preview_nutstore_browse.folders_ready = false;
        return ESP_OK;
    }
    if (!getenv("PICO_SIM_NUTSTORE_FOLDERS")) {
        strcpy(preview_nutstore_browse.message, "模拟器请使用页面下方连接配置");
        return ESP_ERR_NOT_SUPPORTED;
    }
    preview_nutstore_folders = *folder ? preview_nutstore_subfolders : preview_onedrive_folders;
    preview_nutstore_browse.count = !*folder ? 2 : !strcmp(folder, "PicoBox") ? 1 : 0;
    preview_nutstore_browse.folders_ready = true;
    preview_nutstore_request_open = true;
    return ESP_OK;
}
static char preview_account[129];
static cloud_entry_t preview_entries[CLOUD_DAV_RECENT_MAX];
static bool initializing;
void cloud_config_load(cloud_config_t *c){memset(c,0,sizeof(*c));snprintf(c->folder,sizeof(c->folder),"%s",preview_cloud.folder[0]?preview_cloud.folder:CLOUD_DEFAULT_FOLDER);snprintf(c->account,sizeof(c->account),"%s",preview_account);if(preview_cloud.configured)strcpy(c->password,"*");}
esp_err_t cloud_config_load_checked(cloud_config_t *c){if(!c)return ESP_ERR_INVALID_ARG;cloud_config_load(c);return ESP_OK;}
bool cloud_config_valid(const cloud_config_t *c,bool secret){
    return c&&memchr(c->folder,0,sizeof(c->folder))&&memchr(c->account,0,sizeof(c->account))&&memchr(c->password,0,sizeof(c->password))&&
        cloud_relative_path(c->folder)&&cloud_utf8_valid(c->account,strlen(c->account))&&!strpbrk(c->account,":\r\n")&&
        !strpbrk(c->password,"\r\n")&&(!secret||(c->account[0]&&c->password[0]));
}
esp_err_t cloud_config_save(const cloud_config_t *c) {
    if (preview_nutstore_picker && getenv("PICO_SIM_NUTSTORE_FOLDERS")) {
        if (preview_nutstore_request_open) return ESP_ERR_INVALID_STATE;
        snprintf(preview_cloud.folder, sizeof(preview_cloud.folder), "%s", c->folder);
        return ESP_OK;
    }
    simulator_cloud_command = 5;
    return ESP_ERR_NOT_SUPPORTED;
}
esp_err_t cloud_nutstore_save_folder(const char *folder) {
    if (!cloud_relative_path(folder)) return ESP_ERR_INVALID_ARG;
    if (live_nutstore_picker && !getenv("PICO_SIM_NUTSTORE_FOLDERS")) {
        snprintf(simulator_cloud_folder_path, sizeof(simulator_cloud_folder_path), "%s", folder);
        simulator_cloud_command = 8;
        return ESP_OK;
    }
    cloud_close();
    cloud_config_t cfg;
    esp_err_t e = cloud_config_load_checked(&cfg);
    if (e == ESP_OK) {
        snprintf(cfg.folder, sizeof(cfg.folder), "%s", folder);
        e = cloud_config_save(&cfg);
    }
    return e;
}
static cloud_config_t backup_input,backup_output;
static bool backup_read,backup_restored;
static esp_err_t backup_input_error;
// 仅在用户操作备份时，通过私有stdin管道接收密码；不落入快照或参数。/ Receive secrets only for backup via private stdin, never snapshots or argv.
esp_err_t cloud_config_backup_export(cloud_config_t *out){
    if(preview_cloud.busy)return ESP_ERR_INVALID_STATE;
    if(!backup_read){
        backup_read=true;strcpy(backup_input.folder,CLOUD_DEFAULT_FOLDER);
        if(getenv("PICO_SIM_CLOUD_BACKUP_INPUT")){
            char text[2049];size_t n=fread(text,1,2048,stdin);
            text[n]=0;
            cJSON *j=!ferror(stdin)&&fgetc(stdin)==EOF?cJSON_ParseWithLengthOpts(text,n+1,NULL,1):NULL;
            const cJSON *f=cJSON_GetObjectItemCaseSensitive(j,"folder"),*a=cJSON_GetObjectItemCaseSensitive(j,"account"),*p=cJSON_GetObjectItemCaseSensitive(j,"password");
            if(cJSON_IsString(f)&&strlen(f->valuestring)<sizeof(backup_input.folder)&&cJSON_IsString(a)&&strlen(a->valuestring)<sizeof(backup_input.account)&&cJSON_IsString(p)&&strlen(p->valuestring)<sizeof(backup_input.password)){
                strcpy(backup_input.folder,f->valuestring);strcpy(backup_input.account,a->valuestring);strcpy(backup_input.password,p->valuestring);
            }else backup_input_error=ESP_ERR_INVALID_RESPONSE;
            cJSON_Delete(j);memset(text,0,sizeof(text));
        }else if(preview_cloud.configured)backup_input_error=ESP_ERR_NOT_SUPPORTED;
    }
    if(backup_input_error)return backup_input_error;
    *out=backup_input;return cloud_config_valid(out,false)?ESP_OK:ESP_ERR_INVALID_RESPONSE;
}
esp_err_t cloud_config_backup_restore(const cloud_config_t *c){
    if(preview_cloud.busy)return ESP_ERR_INVALID_STATE;
    if(!cloud_config_valid(c,false))return ESP_ERR_INVALID_ARG;
    backup_output=*c;backup_restored=true;return ESP_OK;
}
const cloud_config_t *simulator_cloud_backup_restored(void){return backup_restored?&backup_output:NULL;}
bool simulator_cloud_backup_used(void){return backup_read||backup_restored;}
esp_err_t cloud_config_forget(void){simulator_cloud_command=6;return ESP_ERR_NOT_SUPPORTED;}
void cloud_get_status(cloud_status_t *out) {
    if (preview_service == CLOUD_ONEDRIVE)
        *out = preview_onedrive;
    else
        *out = preview_nutstore_picker ? preview_nutstore_browse : preview_cloud;
}
bool cloud_get_entry(size_t i,cloud_entry_t *out){
    if(preview_service==CLOUD_ONEDRIVE){
        if (i >= preview_onedrive.count) return false;
        *out = preview_onedrive_entries[i];
        if (!preview_onedrive.folders_ready) out->selected = preview_onedrive_selected;
        return true;
    }
    if (preview_nutstore_picker) {
        if (i >= preview_nutstore_browse.count) return false;
        if (live_nutstore_picker && !getenv("PICO_SIM_NUTSTORE_FOLDERS")) {
            *out = (cloud_entry_t){.selectable = true};
            snprintf(out->href, sizeof(out->href), "%s", preview_folder_names[i]);
            snprintf(out->name, sizeof(out->name), "%s", preview_folder_names[i]);
        } else *out = preview_nutstore_folders[i];
        return true;
    }
    if(i>=preview_cloud.count)return false;*out=preview_entries[i];return true;}
esp_err_t cloud_refresh(void) {
    if (preview_service == CLOUD_ONEDRIVE) {
        preview_onedrive.folders_ready = false;
        preview_onedrive.count = preview_onedrive_linked && preview_onedrive_folder[0] ? 1 : 0;
        preview_onedrive_entries = preview_onedrive_files;
        preview_onedrive_selected = false;
        snprintf(preview_onedrive.folder, sizeof(preview_onedrive.folder), "%s", preview_onedrive_folder);
        if (preview_onedrive_linked)
            snprintf(preview_onedrive.indicator, sizeof(preview_onedrive.indicator), "%s",
                     ui_i18n_english() ? "Sample data" : "示例数据");
    } else if (!initializing && simulator_cloud_command != 8 && simulator_cloud_command != 9) {
        simulator_cloud_command = 1;
    }
    return ESP_OK;
}
esp_err_t cloud_toggle(size_t i) {
    if (preview_service == CLOUD_ONEDRIVE) {
        if (i >= preview_onedrive.count || preview_onedrive.folders_ready) return ESP_ERR_INVALID_ARG;
        preview_onedrive_selected = !preview_onedrive_selected;
        return ESP_OK;
    }
    if (i >= preview_cloud.count || !preview_entries[i].selectable) return ESP_ERR_INVALID_ARG;
    preview_entries[i].selected = !preview_entries[i].selected;
    simulator_cloud_command = 2;
    simulator_cloud_index = i;
    return ESP_OK;
}
esp_err_t cloud_download_selected(void) {
    if (preview_service == CLOUD_ONEDRIVE) return ESP_ERR_NOT_SUPPORTED;
    simulator_cloud_command = 3;
    return ESP_OK;
}
void cloud_cancel(void){if(preview_service==CLOUD_ONEDRIVE){preview_onedrive.busy=false;return;}if(!initializing)simulator_cloud_command=4;}
void cloud_close(void){preview_nutstore_request_open=false;}
void cloud_leave(void) {
    cloud_close();
    if (live_nutstore_picker && preview_nutstore_picker && !getenv("PICO_SIM_NUTSTORE_FOLDERS") &&
        simulator_cloud_command != 8)
        simulator_cloud_command = 9;
    preview_nutstore_picker = false;
}
#define app_cloud simulator_descriptor_cloud
#define app_onedrive simulator_descriptor_onedrive
#include "../../main/apps/app_cloud.c"
#include "replay.h"
extern int simulator_route;
static const char *string(const cJSON *o,const char *key){const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,key);return cJSON_IsString(v)?v->valuestring:"";}
static uint64_t number(const cJSON *o,const char *key){const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,key);return cJSON_IsNumber(v)&&v->valuedouble>=0?(uint64_t)v->valuedouble:0;}
static bool boolean(const cJSON *o,const char *key){return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o,key));}
void simulator_cloud_load(const char *file){
    live_nutstore_picker = live_nutstore_picker || getenv("PICO_SIM_LIVE_NUTSTORE_PICKER") != NULL;
    preview_onedrive_linked=getenv("PICO_SIM_ONEDRIVE_LINKED")!=NULL;
    preview_account[0]=0;
    memset(&preview_cloud,0,sizeof(preview_cloud));memset(preview_entries,0,sizeof(preview_entries));snprintf(preview_cloud.folder,sizeof(preview_cloud.folder),"%s",CLOUD_DEFAULT_FOLDER);
    const size_t snapshot_limit = 512 * 1024;
    cJSON *snapshot = NULL;
    FILE *f = fopen(file, "rb");
    if (f) {
        char *data = malloc(snapshot_limit + 1);
        if (data) {
            const size_t n = fread(data, 1, snapshot_limit + 1, f);
            if (n <= snapshot_limit && !ferror(f)) {
                data[n] = 0;
                snapshot = cJSON_ParseWithLengthOpts(data, n + 1, NULL, 1);
            }
            free(data);
        }
        fclose(f);
    }
    if(snapshot){snprintf(preview_account,sizeof(preview_account),"%s",string(snapshot,"account"));preview_cloud.revision=number(snapshot,"revision");preview_cloud.busy=boolean(snapshot,"busy");preview_cloud.configured=boolean(snapshot,"configured");
        preview_cloud.listing_ready=boolean(snapshot,"listing_ready");
        preview_cloud.listing_total=number(snapshot,"listing_total");
        preview_cloud.listing_partial=boolean(snapshot,"listing_partial");preview_cloud.cancel_requested=boolean(snapshot,"cancel_requested");preview_cloud.done=number(snapshot,"done");preview_cloud.total=number(snapshot,"total");preview_cloud.failed=number(snapshot,"failed");preview_cloud.bytes_done=number(snapshot,"bytes_done");preview_cloud.bytes_total=number(snapshot,"bytes_total");snprintf(preview_cloud.folder,sizeof(preview_cloud.folder),"%s",string(snapshot,"folder"));snprintf(preview_cloud.message,sizeof(preview_cloud.message),"%s",string(snapshot,"message"));snprintf(preview_cloud.indicator,sizeof(preview_cloud.indicator),"%s",string(snapshot,"indicator"));const cJSON *entries=cJSON_GetObjectItemCaseSensitive(snapshot,"entries");
        if(cJSON_IsArray(entries))for(const cJSON *i=entries->child;i&&preview_cloud.count<CLOUD_DAV_RECENT_MAX;i=i->next){cloud_entry_t *out=&preview_entries[preview_cloud.count++];snprintf(out->name,sizeof(out->name),"%s",string(i,"name"));snprintf(out->filename,sizeof(out->filename),"%s",string(i,"filename"));snprintf(out->error,sizeof(out->error),"%s",string(i,"error"));out->bytes=number(i,"bytes");out->date_ms=number(i,"date_ms");out->selected=boolean(i,"selected");out->selectable=boolean(i,"selectable");out->date_fallback=boolean(i,"date_fallback");}
        const cJSON *picker = cJSON_GetObjectItemCaseSensitive(snapshot, "folder_picker");
        if (live_nutstore_picker && cJSON_IsObject(picker)) {
            preview_nutstore_picker = true;
            preview_nutstore_browse = (cloud_status_t){
                .configured = preview_cloud.configured,
                .busy = preview_cloud.busy,
                .folders_ready = boolean(picker, "ready"),
                .listing_partial = boolean(picker, "partial"),
            };
            snprintf(preview_nutstore_browse.folder, sizeof(preview_nutstore_browse.folder), "%s", string(picker, "path"));
            snprintf(preview_nutstore_browse.message, sizeof(preview_nutstore_browse.message), "%s", preview_cloud.message);
            const cJSON *folders = cJSON_GetObjectItemCaseSensitive(picker, "entries");
            if (cJSON_IsArray(folders)) {
                for (const cJSON *entry = folders->child; entry && preview_nutstore_browse.count < CLOUD_DAV_ENTRY_MAX; entry = entry->next) {
                    if (cJSON_IsString(entry) && strlen(entry->valuestring) < sizeof(preview_folder_names[0]))
                        strcpy(preview_folder_names[preview_nutstore_browse.count++], entry->valuestring);
                }
            }
        }
    }else strcpy(preview_cloud.message,"请配置坚果云账号和应用密码");cJSON_Delete(snapshot);
}
bool simulator_restore_nutstore_picker(cloud_folder_picker_t *picker, unsigned page) {
    if (!live_nutstore_picker || !preview_nutstore_picker) return false;
    picker->requested = true;
    picker->service = CLOUD_NUTSTORE;
    picker->page = page;
    snprintf(picker->path, sizeof(picker->path), "%s", preview_nutstore_browse.folder);
    return true;
}

void simulator_cloud(uint8_t *fb,const char *file,int page,const char *events,bool onedrive){
    live_nutstore_picker = !onedrive;
    simulator_cloud_load(file);
    initializing=true;app_ctx_t ctx={.fb=fb,.now_ms=1000};if(onedrive)enter_onedrive(&ctx);else enter(&ctx);initializing=false;simulator_cloud_command=0;simulator_cloud_index=-1;s_cloud_page=page<0?0:(unsigned)page;
    s_cloud_folder_picker = simulator_restore_nutstore_picker(&s_folder_picker, s_cloud_page);
    simulator_replay(&ctx,gesture,key,events);render(&ctx,fb);simulator_cloud_page=s_cloud_folder_picker ? (int)s_folder_picker.page : (int)s_cloud_page;simulator_cloud_folder_picker=s_cloud_folder_picker;if(ctx.request_app)simulator_route=app_index_of(ctx.request_app);
}
