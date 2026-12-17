# SPDX-License-Identifier: Apache-2.0
"""Production HTTPS fetch control flow with fake transport and isolated files; no credentials/network."""
from pathlib import Path
import subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'main/cloud/cloud_sync.c').read_text()
protocol=(ROOT/'main/cloud/cloud_protocol.c').read_text()
def function(text,name):
    start=text.index(name+'(');start=text.rfind('\n',0,start)+1
    opening=text.index('{',start);depth=1;end=opening+1
    while depth:
        if text[end]=='{':depth+=1
        elif text[end]=='}':depth-=1
        end+=1
    return text[start:end]
preamble=r'''
#include "ui/ui_i18n.h"
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "esp_err.h"
#define CLOUD_CACHE "."
#define ONEDRIVE_URL_MAX 4096
#define DEFAULT_HTTP_BUF_SIZE 512
#define CLOUD_CONNECT_TIMEOUT_MS 15000
#define CLOUD_READ_TIMEOUT_MS 5000
#define HTTP_EVENT_ON_HEADER 1
#define HTTP_METHOD_PROPFIND 1
#define HTTP_METHOD_GET 2
#define HTTP_AUTH_TYPE_BASIC 1
#define HTTP_AUTH_TYPE_NONE 0
#define pdMS_TO_TICKS(x) (x)
#define portMAX_DELAY 0
#define ESP_LOGW(...) ((void)0)
static int scenario,requests,closed,cleaned,notices,failures;
static bool cancel;
static int s_lock;
static bool s_session_fatal, s_notice_error;
static int new_links, version_checks;
static enum { CLOUD_NUTSTORE, CLOUD_ONEDRIVE } s_service;
static struct {char account[129],password[129],folder[241];} s_config;
static struct {uint64_t bytes_done,bytes_total;unsigned revision;} s_status;
typedef struct {char etag[129],retry[32],encoding[32];char *location;} response_headers_t;
typedef struct {char *location;int status;bool diagnostic_written;} cloud_download_response_t;
typedef struct {int event_id;void *user_data;char *header_key,*header_value;} esp_http_client_event_t;
typedef struct {const char *url,*username,*password;int auth_type;void *crt_bundle_attach;bool disable_auto_redirect;int timeout_ms,buffer_size,buffer_size_tx;esp_err_t(*event_handler)(esp_http_client_event_t*);void *user_data;} esp_http_client_config_t;
typedef struct FakeClient {esp_http_client_config_t config;int attempt,read_count;bool open,complete;} *esp_http_client_handle_t;
static esp_err_t esp_crt_bundle_attach(void *unused){(void)unused;return ESP_OK;}
static bool cancelled(void){return cancel;}
static esp_err_t budget(void){return ESP_OK;}
static void notice(const char *v,const char *i){(void)v;(void)i;++notices;}
static void fail_notice(const char *v,const char *i){(void)v;(void)i;++failures;s_notice_error=true;}
static void xSemaphoreTake(int a,int b){(void)a;(void)b;}
static void xSemaphoreGive(int a){(void)a;}
static void vTaskDelay(int a){(void)a;}
typedef struct {bool network_ready;} read_pico_transfer_status_t;
static void read_pico_transfer_get_status(read_pico_transfer_status_t *s){s->network_ready=true;}
static esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config){
    assert(config->timeout_ms>=10000&&config->disable_auto_redirect);
    if(s_service==CLOUD_ONEDRIVE){
        assert(config->auth_type==HTTP_AUTH_TYPE_NONE&&!config->username&&!config->password);
    }else{
        assert(config->auth_type==HTTP_AUTH_TYPE_BASIC&&config->username&&config->password);
    }
    struct FakeClient *c=calloc(1,sizeof(*c));c->config=*config;c->attempt=++requests;
    if(scenario==15){
        const char *url=c->attempt==1?"https://public.dm.files.1drv.com/link1":
                        c->attempt==2?"https://public.dm.files.1drv.com/next":"https://public.dm.files.1drv.com/link2";
        assert(c->attempt<=3&&!strcmp(config->url,url));
    }
    return c;
}
static void esp_http_client_set_method(esp_http_client_handle_t c,int m){(void)c;assert(m==HTTP_METHOD_GET||m==HTTP_METHOD_PROPFIND);}
static void esp_http_client_set_header(esp_http_client_handle_t c,const char *k,const char *v){(void)c;(void)k;(void)v;}
static esp_err_t esp_http_client_open(esp_http_client_handle_t c,int n){(void)n;
    // ESP-IDF must fit the full request line into the TX buffer, including the signed query.
    const char *request_target=strchr(c->config.url+strlen("https://"),'/');
    const unsigned tx=c->config.buffer_size_tx>0?(unsigned)c->config.buffer_size_tx:512u;
    if(request_target&&strlen(request_target)+sizeof("GET  HTTP/1.1\r\n")>tx)return ESP_FAIL;
    if((scenario==0&&c->attempt==1)||scenario==7||scenario==8)return ESP_FAIL;c->open=true;return ESP_OK;}
static int esp_http_client_write(esp_http_client_handle_t c,const char *p,int n){(void)c;(void)p;return n;}
static int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c){
    if(scenario==1&&c->attempt==1)return -1;
    esp_http_client_event_t event={HTTP_EVENT_ON_HEADER,c->config.user_data,"ETag",scenario==5?"different":scenario==11?"":"token"};
    c->config.event_handler(&event);if (scenario==13||(scenario==15&&c->attempt==1)) {
        esp_http_client_event_t redirect={HTTP_EVENT_ON_HEADER,c->config.user_data,"Location","https://public.dm.files.1drv.com/next"};
        c->config.event_handler(&redirect);
    }
    return scenario==12||scenario==13||(scenario==15&&c->attempt==1)?0:6;
}
static int esp_http_client_get_status_code(esp_http_client_handle_t c){
    if(!c->open)return 0;
    if(scenario==4)return 401;
    if(scenario==13||(scenario==15&&c->attempt==1))return 302;
    if(scenario==14||(scenario==15&&c->attempt==2))return 403;
    return 200;
}
static esp_err_t esp_http_client_get_and_clear_last_tls_error(esp_http_client_handle_t c,int *tls,int *flags){(void)c;*tls=scenario==8?-99:0;*flags=scenario==8?1:0;return ESP_FAIL;}
static bool esp_http_client_is_chunked_response(esp_http_client_handle_t c){(void)c;return scenario==12;}
static void esp_http_client_set_timeout_ms(esp_http_client_handle_t c,int ms){(void)c;assert(ms>=5000);}
static int esp_http_client_read(esp_http_client_handle_t c,char *out,int cap){(void)cap;
    if((scenario==2||scenario==3)&&c->attempt==1){if(c->read_count++==0){memcpy(out,"# N",3);return 3;}return scenario==2?-1:0;}
    if(c->read_count++){c->complete=true;return 0;}
    memcpy(out,scenario==6?"# Bad\n":"# Note",6);if(scenario==10)cancel=true;return 6;
}
static bool esp_http_client_is_complete_data_received(esp_http_client_handle_t c){return c->complete;}
static void esp_http_client_close(esp_http_client_handle_t c){(void)c;++closed;}
static void esp_http_client_cleanup(esp_http_client_handle_t c){++cleaned;free(c);}
static esp_err_t document_store_hash_file(const char *path,char hash[65],uint64_t *bytes){
    FILE *f=fopen(path,"rb");assert(f);char body[32];size_t n=fread(body,1,sizeof(body),f);fclose(f);
    *bytes=n;strcpy(hash,n==6&&!memcmp(body,"# Note",6)?"good":"bad");return ESP_OK;
}
static const char *propfind="fixture";
typedef bool (*cancel_fn)(void);
typedef void (*retry_fn)(void);
static bool onedrive_download_url_valid(const char *url){return !strncmp(url,"https://public.dm.files.1drv.com/",strlen("https://public.dm.files.1drv.com/"));}
static esp_err_t onedrive_download_url(const char *folder,const char *path,const char *id,char *url,int *status,
                                      cancel_fn should_cancel,retry_fn retry){
    (void)folder;(void)retry;assert(!should_cancel());
    assert(!strcmp(path,"note.md")&&!strcmp(id,"item!1"));
    snprintf(url,ONEDRIVE_URL_MAX,"https://public.dm.files.1drv.com/link%d",++new_links);
    *status=302;
    return ESP_OK;
}
static esp_err_t onedrive_verify_file(const char *folder,const char *path,const char *id,const char *etag,
                                      uint64_t expected,int *status,cancel_fn should_cancel,retry_fn retry){
    (void)folder;(void)retry;assert(!should_cancel());
    assert(!strcmp(path,"note.md")&&!strcmp(id,"item!1")&&!strcmp(etag,"etag")&&expected==6);
    ++version_checks;
    *status=200;
    return ESP_OK;
}
'''
main=r'''
int main(void){
    for(scenario=0;scenario<=12;++scenario){
        requests=closed=cleaned=notices=failures=0;cancel=false;s_session_fatal=false;
        FILE *f=fopen("body","wb");assert(f);fwrite("old",1,3,f);fclose(f);
        char hash[65];uint64_t bytes=0;
        esp_err_t e=fetch_url("https://example.invalid/article.md",false,true,"body",scenario==9?3:100,6,"good","token",hash,&bytes,NULL);
        assert(closed==requests&&cleaned==requests);
        if(scenario<=3||scenario==11||scenario==12){assert(e==ESP_OK&&bytes==6&&!strcmp(hash,"good")&&failures==0);assert(requests==(scenario>=11?1:2));}
        else {assert(e!=ESP_OK);assert(requests==(scenario==7?3:1));}
        if(scenario==4||scenario==5||scenario==8||scenario==9){f=fopen("body","rb");char b[4]={0};fread(b,1,3,f);fclose(f);assert(!strcmp(b,"old"));}
        if(scenario==7||scenario==8)assert(failures==1);
    }
    scenario=12;
    s_status.bytes_done=4;s_status.bytes_total=8;unsigned revision=s_status.revision;
    assert(fetch_url("https://example.invalid/article.md",false,false,"body",100,6,"good",NULL,NULL,NULL,NULL)==ESP_OK);
    assert(s_status.bytes_done==4&&s_status.bytes_total==8&&s_status.revision==revision);
    s_service=CLOUD_ONEDRIVE; scenario=12; cancel=false;
    char location[ONEDRIVE_URL_MAX];
    cloud_download_response_t response={.location=location};
    assert(fetch_url("https://public.dm.files.1drv.com/mock",false,false,"body",100,6,"good",NULL,NULL,NULL,&response)==ESP_OK);
    assert(response.status==200);
    assert(s_status.bytes_done==4&&s_status.bytes_total==8&&s_status.revision==revision);
    scenario=13;
    assert(fetch_url("https://public.dm.files.1drv.com/mock",false,true,"body",100,6,NULL,NULL,NULL,NULL,&response)!=ESP_OK);
    assert(response.status==302&&!strcmp(location,"https://public.dm.files.1drv.com/next"));
    scenario=14;
    assert(fetch_url("https://public.dm.files.1drv.com/mock",false,true,"body",100,6,NULL,NULL,NULL,NULL,&response)!=ESP_OK);
    assert(response.status==403&&!*location);
    scenario=15;requests=0; failures=0; s_notice_error=false;
    assert(fetch_onedrive("note.md","item!1",true,"body",100,6,"good","etag",NULL,NULL)==ESP_OK);
    assert(requests==3&&new_links==2&&version_checks==1&&failures==0);
    assert(s_status.bytes_done==6&&s_status.bytes_total==6&&s_status.revision>revision);
    scenario=16;requests=0;failures=0;
    char long_url[ONEDRIVE_URL_MAX];
    const char *signed_url="https://my.microsoftpersonalcontent.com/personal/mock/_layouts/15/download.aspx?tempauth=";
    strcpy(long_url,signed_url);
    memset(long_url+strlen(signed_url),'x',sizeof(long_url)-strlen(signed_url)-1);
    long_url[sizeof(long_url)-1]=0;
    assert(fetch_url(long_url,false,true,"body",100,6,"good",NULL,NULL,NULL,&response)==ESP_OK);
    assert(requests==1&&failures==0);
    puts("PASS: OneDrive signed request fits the TX buffer up to the supported URL limit.");
    puts("PASS: OneDrive follows the CDN redirect, refreshes an expired link and checks version before commit.");
    puts("PASS: production fetch recovers transient connect/header/read/short-body failures; rejects auth/cert/version/hash/size failures, cancellation and corrupt data; chunked response accepted.");
}
'''
with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='cloud-transport-') as tmp:
    work=Path(tmp);test=work/'test.c';binary=work/'test'
    chunks=[preamble,function(protocol,'cloud_etag_version'),function(protocol,'cloud_etag_same'),function(source,'strong_etag'),function(source,'network_diagnostic'),function(source,'http_event'),function(source,'fetch_url'),function(source,'onedrive_retry_notice'),function(source,'fetch_onedrive'),main]
    test.write_text('\n'.join(chunks))
    subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-fsanitize=address,undefined','-I'+str(ROOT/'tools/simulator/include'),'-I'+str(ROOT/'main'),str(ROOT/'main/ui/ui_i18n.c'),str(test),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],cwd=work,check=True)
