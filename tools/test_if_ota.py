# SPDX-License-Identifier: Apache-2.0
"""IF本地升级项目隔离与边界检查。 / Project isolation and bounds for local IF upgrades."""
from pathlib import Path
import subprocess,tempfile,re,sys
root=Path(__file__).resolve().parents[1]
source=(root/'main/ota_update.c').read_text()
def function(name):
    m=re.search(r'^(?:static )?[^\n]+\b'+name+r'\([^;{}]*?\)\s*\{',source,re.M)
    assert m,name
    n=m.end();depth=1
    while depth:
        if source[n]=='{':depth+=1
        elif source[n]=='}':depth-=1
        n+=1
    return source[m.start():n]
unit=r'''
#include "ui/ui_i18n.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "ota_update.h"
#define ESP_IMAGE_HEADER_MAGIC 0xe9
#define ESP_APP_DESC_MAGIC_WORD 0xabcd5432
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_FAIL -1
typedef struct {unsigned char magic,padding[23];} esp_image_header_t;
typedef struct {unsigned address,data_len;} esp_image_segment_header_t;
typedef struct {unsigned magic_word,secure_version,reserv1[2];char version[32],project_name[32];unsigned char padding[144],app_elf_sha256[32];} esp_app_desc_t;
#define SPI_FLASH_SEC_SIZE 4096
#define ESP_PARTITION_SUBTYPE_APP_FACTORY 0
#define ESP_PARTITION_TYPE_DATA 1
#define ESP_PARTITION_SUBTYPE_DATA_OTA 0
typedef struct {size_t size;int subtype;uint32_t address;} esp_partition_t;
typedef struct {uint8_t raw[32];} esp_ota_select_entry_t;
static esp_app_desc_t current={.magic_word=ESP_APP_DESC_MAGIC_WORD,.version="0.3.3-rc83-if.1",.project_name="Read_Pico_IF"};
static esp_partition_t target={.size=4*1024*1024,.subtype=16};
static int no_slot;
static const esp_app_desc_t *esp_app_get_description(void){return &current;}
static const esp_partition_t *esp_ota_get_next_update_partition(void *unused){(void)unused;return no_slot?NULL:&target;}
typedef enum {ESP_OTA_IMG_UNDEFINED,ESP_OTA_IMG_PENDING_VERIFY,ESP_OTA_IMG_VALID,ESP_OTA_IMG_INVALID} esp_ota_img_states_t;
static esp_ota_img_states_t boot_state=ESP_OTA_IMG_PENDING_VERIFY;
static bool s_boot_unconfirmed,mark_persists,can_rollback;
static esp_err_t read_state_error,mark_error,raw_read_error;
static bool erased_otadata;
static unsigned mark_calls,reject_calls;
static const esp_partition_t *esp_ota_get_running_partition(void){return no_slot?NULL:&target;}
static esp_err_t esp_ota_get_state_partition(const esp_partition_t *p,esp_ota_img_states_t *out){
 assert(p==&target);*out=boot_state;return read_state_error;
}
static const esp_partition_t *esp_partition_find_first(int type,int subtype,const char *label){
 assert(type==ESP_PARTITION_TYPE_DATA&&subtype==ESP_PARTITION_SUBTYPE_DATA_OTA&&!label);return &target;
}
static esp_err_t esp_partition_read(const esp_partition_t *p,size_t offset,void *buf,size_t length){
 assert(p==&target&&length==sizeof(esp_ota_select_entry_t));
 assert(offset==0||offset==SPI_FLASH_SEC_SIZE);
 if(raw_read_error)return raw_read_error;
 memset(buf,erased_otadata||offset==0?0xff:0,length);
 return ESP_OK;
}
static esp_err_t esp_ota_mark_app_valid_cancel_rollback(void){
 ++mark_calls;if(mark_error==ESP_OK&&mark_persists)boot_state=ESP_OTA_IMG_VALID;return mark_error;
}
static bool esp_ota_check_rollback_is_possible(void){return can_rollback;}
static esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot(void){++reject_calls;return ESP_FAIL;}
typedef int nvs_handle_t;
#define NVS_READONLY 0
#define ESP_ERR_NVS_NOT_FOUND 0x1102
static uint8_t marker_bytes[36];
static size_t marker_size;
static esp_err_t esp_ota_get_partition_description(const esp_partition_t *p,esp_app_desc_t *d){
 if(p!=&target)return ESP_ERR_INVALID_STATE;
 *d=current;return ESP_OK;
}
static esp_err_t nvs_open(const char *space,int mode,nvs_handle_t *h){
 assert(!strcmp(space,"if_install")&&mode==NVS_READONLY);*h=1;return ESP_OK;
}
static esp_err_t nvs_get_blob(nvs_handle_t h,const char *key,void *out,size_t *n){
 assert(h==1&&!strcmp(key,"ota_local_v1"));
 if(!marker_size)return ESP_ERR_NVS_NOT_FOUND;
 assert(*n>=marker_size);memcpy(out,marker_bytes,marker_size);*n=marker_size;return ESP_OK;
}
static void nvs_close(nvs_handle_t h){assert(h==1);}
static esp_err_t settings_storage_put_blob(const char *space,const char *key,const void *p,size_t n){
 assert(!strcmp(space,"if_install")&&!strcmp(key,"ota_local_v1")&&n<=sizeof(marker_bytes));
 memcpy(marker_bytes,p,n);marker_size=n;return ESP_OK;
}
static esp_err_t settings_storage_erase(const char *space,const char *key){
 assert(!strcmp(space,"if_install")&&!strcmp(key,"ota_local_v1"));
 marker_size=0;return ESP_OK;
}
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
'''
unit+='\n'.join(function(n) for n in ('set_message','copy_field','read_candidate','pico_ota_inspect',
    'running_slot_state','pico_ota_needs_boot_check','pico_ota_confirm_running',
    'pico_ota_reject_running','pico_ota_boot_unconfirmed'))
marker=source[source.index('#define UPDATE_STARTUP_NS'):source.index('static esp_err_t note_local_install(const esp_partition_t *target) {')]
unit+='\n'+marker+'\n'+function('note_local_install')+'\n'+function('pico_ota_take_update_startup')
unit+=r'''
static void candidate(const char *path,const char *project,const char *version){
 esp_image_header_t h={.magic=ESP_IMAGE_HEADER_MAGIC};
 esp_image_segment_header_t s={.data_len=sizeof(esp_app_desc_t)};
 esp_app_desc_t d={.magic_word=ESP_APP_DESC_MAGIC_WORD};
 snprintf(d.project_name,sizeof(d.project_name),"%s",project);snprintf(d.version,sizeof(d.version),"%s",version);
 FILE *f=fopen(path,"wb");assert(f);assert(fwrite(&h,1,sizeof(h),f)==sizeof(h));assert(fwrite(&s,1,sizeof(s),f)==sizeof(s));assert(fwrite(&d,1,sizeof(d),f)==sizeof(d));assert(!fclose(f));
}
int main(int argc,char **argv){
 assert(argc==2||argc==3||argc==4);const char *path=argv[1];pico_ota_info_t info;
 if(argc>=3){
    snprintf(current.version,sizeof(current.version),"%s",argc==4?argv[3]:"0.2.9-beta.3t");
    assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
    assert(!strcmp(info.candidate_version,argv[2]));
    puts("PASS: built firmware accepted by the local upgrade inspector");
    return 0;
 }
 assert(!strcmp(PICO_OTA_UPDATE_PATH,"/sdcard/Pico-IF-update.bin"));
 assert(pico_ota_inspect(path,&info)==ESP_ERR_NOT_FOUND&&!info.ready);
 candidate(path,"Read_Pico_IF","0.3.3-rc83-if.2");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 no_slot=1;assert(pico_ota_inspect(path,&info)==ESP_ERR_NOT_SUPPORTED&&!info.ready);no_slot=0;
 target.size=10;assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_SIZE&&!info.ready);target.size=4*1024*1024;
 candidate(path,"Read_Pico","0.3.3-rc84");assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_RESPONSE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.3.3-rc83-if.1");assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.3.3-rc83-if.2");FILE *f=fopen(path,"r+b");assert(f);fputc(0,f);fclose(f);assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_RESPONSE&&!info.ready);
 f=fopen(path,"wb");assert(f);fputc(0,f);fclose(f);assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_SIZE&&!info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.1.6-beta3");
 candidate(path,"Read_Pico_IF","0.1.6-beta3-r2");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.1.6-beta3-r2");
 assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.1.6");
 candidate(path,"Read_Pico_IF","0.1.7-beta");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.1.7-beta");assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.1.7-beta-r2");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.1.7-beta-r2");assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.2.0-beta.9");
 candidate(path,"Read_Pico_IF","0.2.0-r9t1");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.2.0-r9t1");
 assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.2.0-r9t2");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.2.0-r9t2");
 assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.2.0-r9t3");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.2.0-r9t3");
 assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.2.0-r9t4");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.2.0-r9t4");
 assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.2.0-r9t5");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.2.0-r9t5");
 assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.2.0-r9t6");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.2.0-r9t6");
 assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.2.0-r9t7");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 snprintf(current.version,sizeof(current.version),"%s","0.2.0-r9t7");
 assert(pico_ota_inspect(path,&info)==ESP_ERR_INVALID_STATE&&!info.ready);
 candidate(path,"Read_Pico_IF","0.2.0-beta.9");assert(pico_ota_inspect(path,&info)==ESP_OK&&info.ready);
 read_state_error=ESP_ERR_NOT_FOUND;erased_otadata=true;
 assert(!pico_ota_needs_boot_check()&&!pico_ota_boot_unconfirmed()&&!mark_calls);
 raw_read_error=ESP_FAIL;
 assert(pico_ota_needs_boot_check()&&pico_ota_boot_unconfirmed()&&!mark_calls);
 raw_read_error=ESP_OK;erased_otadata=false;
 assert(pico_ota_needs_boot_check()&&pico_ota_boot_unconfirmed()&&!mark_calls);
 assert(pico_ota_confirm_running()==ESP_ERR_INVALID_RESPONSE&&!mark_calls);
 read_state_error=ESP_FAIL;
 assert(pico_ota_needs_boot_check()&&pico_ota_boot_unconfirmed()&&!mark_calls);
 read_state_error=ESP_OK;
 assert(pico_ota_needs_boot_check()&&pico_ota_boot_unconfirmed());
 mark_error=ESP_FAIL;
 assert(pico_ota_confirm_running()==ESP_FAIL&&pico_ota_boot_unconfirmed()&&mark_calls==1);
 mark_error=ESP_OK;
 assert(pico_ota_confirm_running()==ESP_ERR_INVALID_STATE&&pico_ota_boot_unconfirmed()&&mark_calls==2);
 mark_persists=true;
 assert(pico_ota_confirm_running()==ESP_OK&&!pico_ota_boot_unconfirmed()&&mark_calls==3);
 assert(pico_ota_confirm_running()==ESP_OK&&mark_calls==3&&!pico_ota_needs_boot_check());
 boot_state=ESP_OTA_IMG_PENDING_VERIFY;read_state_error=ESP_FAIL;
 assert(pico_ota_confirm_running()==ESP_FAIL&&pico_ota_boot_unconfirmed()&&mark_calls==3);
 read_state_error=ESP_OK;
 assert(pico_ota_reject_running()==ESP_ERR_NOT_FOUND&&pico_ota_boot_unconfirmed()&&reject_calls==0);
 can_rollback=true;
 assert(pico_ota_reject_running()==ESP_FAIL&&pico_ota_boot_unconfirmed()&&reject_calls==1);
 assert(pico_ota_take_update_startup());
 assert(note_local_install(&target)==ESP_OK&&marker_size);
 assert(!pico_ota_take_update_startup()&&!marker_size);
 assert(note_local_install(&target)==ESP_OK);
 ++target.address;
 assert(pico_ota_take_update_startup()&&!marker_size);
 assert(note_local_install(&target)==ESP_OK);
 ++current.app_elf_sha256[0];
 assert(pico_ota_take_update_startup()&&!marker_size);
 boot_state=ESP_OTA_IMG_VALID;
 assert(!pico_ota_take_update_startup());
 boot_state=ESP_OTA_IMG_PENDING_VERIFY;read_state_error=ESP_FAIL;
 assert(!pico_ota_take_update_startup());
 puts("PASS startup splash for unconfirmed online or legacy OTA, local opt-out, mismatched builds and slots, and confirmed reboot exclusion");
 puts("PASS OTA state readback, failed confirmation retry, and unavailable or failed rollback");
 puts("PASS IF local upgrade identity, beta3-to-r2, same-version rejection, missing slot, capacity, malformed header and truncation");
}
'''
with tempfile.TemporaryDirectory(prefix='if-ota-') as temp:
    work=Path(temp);file=work/'test.c';file.write_text(unit);binary=work/'test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-I'+str(root/'tools/html_text_stubs'),'-I'+str(root/'main'),str(root/'main/ui/ui_i18n.c'),str(file),'-o',str(binary)],check=True)
    subprocess.run([str(binary),str(work/'candidate.bin')],check=True)
    if len(sys.argv) in (3,4):
        subprocess.run([binary, Path(sys.argv[1]).resolve(), *sys.argv[2:]], check=True)
