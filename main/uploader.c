#include "uploader.h"
#include "ota.h"
#include "runtime.h"
#include "upload_queue.h"
#include "cellular.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "nvs.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <time.h>

static atomic_int last_status;
int uploader_last_status(void) {return atomic_load(&last_status);}
typedef struct {char data[4096];size_t used;bool overflow;} reply_t;
static esp_err_t receive(esp_http_client_event_t *event)
{
    reply_t *reply=event->user_data;
    if(event->event_id==HTTP_EVENT_ON_DATA && event->data_len>0) {
        if(reply->used+event->data_len>=sizeof(reply->data)){reply->overflow=true;return ESP_FAIL;}
        memcpy(reply->data+reply->used,event->data,event->data_len);reply->used+=event->data_len;reply->data[reply->used]=0;
    }
    return ESP_OK;
}
static bool acknowledged(const upload_batch_t *batch,const char *response)
{
    cJSON *root=cJSON_Parse(response);if(!root)return false;
    cJSON *accepted=cJSON_GetObjectItemCaseSensitive(root,"accepted");
    bool ok=cJSON_IsArray(accepted) && cJSON_GetArraySize(accepted)==(int)batch->count;
    for(unsigned i=0;ok && i<batch->count;i++) {
        bool found=false;cJSON *item;
        cJSON_ArrayForEach(item,accepted)if(cJSON_IsString(item) && !strcmp(item->valuestring,batch->ids[i]))found=true;
        if(!found)ok=false;
    }
    cJSON_Delete(root);return ok;
}
static int exchange(const char *url,const char *authorization,const char *body,reply_t *reply)
{
    memset(reply,0,sizeof(*reply));
    esp_http_client_config_t options={.url=url,.method=body?HTTP_METHOD_POST:HTTP_METHOD_GET,.timeout_ms=25000,.crt_bundle_attach=esp_crt_bundle_attach,.event_handler=receive,.user_data=reply,.disable_auto_redirect=true,.buffer_size=2048,.buffer_size_tx=1024};
    esp_http_client_handle_t client=esp_http_client_init(&options);if(!client)return -1;
    esp_http_client_set_header(client,"Authorization",authorization);
    if(body){esp_http_client_set_header(client,"Content-Type","application/json");esp_http_client_set_post_field(client,body,strlen(body));}
    esp_err_t error=esp_http_client_perform(client);
    int status=error==ESP_OK && !reply->overflow?esp_http_client_get_status_code(client):-1;
    esp_http_client_cleanup(client);return status;
}
typedef struct {char server[128];char id[25];char result[1025];uint8_t pending;} remote_result_t;
static bool send_result(nvs_handle_t cache,remote_result_t *saved,const char *authorization,reply_t *reply)
{
    cJSON *root=cJSON_CreateObject();if(!root)return false;cJSON_AddStringToObject(root,"result",saved->result);
    char *body=cJSON_PrintUnformatted(root);cJSON_Delete(root);if(!body)return false;
    char url[240];snprintf(url,sizeof(url),"%s/v1/device/commands/%s/result",saved->server,saved->id);
    int status=exchange(url,authorization,body,reply);free(body);
    ESP_LOGI("upload","Command result acknowledgement HTTP=%d",status);
    if(status!=204 && status!=401 && status!=404 && status!=409)return false;
    saved->pending=0;
    return nvs_set_blob(cache,"last",saved,sizeof(*saved))==ESP_OK && nvs_commit(cache)==ESP_OK;
}
static void commands(const char *server,const char *authorization,reply_t *reply)
{
    nvs_handle_t cache;if(nvs_open("remote_cmd",NVS_READWRITE,&cache)!=ESP_OK)return;
    remote_result_t saved={0};size_t n=sizeof(saved);
    bool loaded=nvs_get_blob(cache,"last",&saved,&n)==ESP_OK;
    if(loaded && n==128+25+513){saved.pending=1;}
    else if(!loaded || n!=sizeof(saved)){memset(&saved,0,sizeof(saved));loaded=false;}
    saved.server[127]=0;saved.id[24]=0;saved.result[1024]=0;
    if(saved.pending && !send_result(cache,&saved,authorization,reply)){nvs_close(cache);return;}
    char url[240];snprintf(url,sizeof(url),"%s/v1/device/commands/next",server);
    if(exchange(url,authorization,NULL,reply)!=200){nvs_close(cache);return;}
    cJSON *root=cJSON_Parse(reply->data);
    cJSON *id=cJSON_GetObjectItemCaseSensitive(root,"id"),*text=cJSON_GetObjectItemCaseSensitive(root,"text");
    if(!cJSON_IsString(id) || !cJSON_IsString(text) || strlen(id->valuestring)!=24 || strspn(id->valuestring,"0123456789abcdef")!=24 || strlen(text->valuestring)>=TRACKER_COMMAND_SIZE){cJSON_Delete(root);nvs_close(cache);return;}
    char command_id[25],command[TRACKER_COMMAND_SIZE];strcpy(command_id,id->valuestring);strcpy(command,text->valuestring);cJSON_Delete(root);
    if(!loaded || strcmp(saved.id,command_id) || strcmp(saved.server,server)) {
        memset(&saved,0,sizeof(saved));snprintf(saved.server,sizeof(saved.server),"%s",server);strcpy(saved.id,command_id);saved.pending=1;
        strcpy(saved.result,"ERR EXECUTION_INTERRUPTED");
        if(nvs_set_blob(cache,"last",&saved,sizeof(saved))!=ESP_OK || nvs_commit(cache)!=ESP_OK){nvs_close(cache);return;}
        runtime_server(command,saved.result,sizeof(saved.result));
        memset(command,0,sizeof(command));
        if(nvs_set_blob(cache,"last",&saved,sizeof(saved))!=ESP_OK || nvs_commit(cache)!=ESP_OK){nvs_close(cache);return;}
    }
    send_result(cache,&saved,authorization,reply);nvs_close(cache);
}
upload_result_t uploader_run(const tracker_config_t *config)
{
    upload_result_t report={.kind=UPLOAD_SKIPPED};
    if(!config->phones[0][0] || !config->apn[0] || strncmp(config->server,"https://",8) || time(NULL)<1735689600)return report;
    nvs_handle_t handle;char token[128];size_t length=sizeof(token);
    if(nvs_open("cloud",NVS_READONLY,&handle)!=ESP_OK)return report;
    esp_err_t loaded=nvs_get_str(handle,"device_token",token,&length);nvs_close(handle);if(loaded!=ESP_OK)return report;
    upload_batch_t *batch=calloc(1,sizeof(*batch));reply_t *reply=calloc(1,sizeof(*reply));
    if(!batch || !reply){free(batch);free(reply);return report;}
    bool has_batch=upload_queue_read(config->server,batch);
    if(!cellular_connect(config)){atomic_store(&last_status,-1);report.kind=UPLOAD_CONNECT_FAILED;free(batch);free(reply);return report;}
    report.kind=UPLOAD_SUCCESS;
    char url[160],authorization[136];
    size_t end=strlen(config->server);while(end && config->server[end-1]=='/')end--;
    snprintf(url,sizeof(url),"%.*s/v1/telemetry",(int)end,config->server);
    snprintf(authorization,sizeof(authorization),"Bearer %s",token);
    int64_t deadline=esp_timer_get_time()+35000000;
    commands(config->server,authorization,reply);
    runtime_settings_report_poll();
    has_batch=upload_queue_read(config->server,batch);
    for(unsigned attempt=0;has_batch && attempt<8;attempt++) {
        memset(reply,0,sizeof(*reply));
        esp_http_client_config_t options={.url=url,.method=HTTP_METHOD_POST,.timeout_ms=25000,.crt_bundle_attach=esp_crt_bundle_attach,.event_handler=receive,.user_data=reply,.disable_auto_redirect=true,.buffer_size=2048,.buffer_size_tx=1024};
        esp_http_client_handle_t client=esp_http_client_init(&options);if(!client)break;
        esp_http_client_set_header(client,"Content-Type","application/json");esp_http_client_set_header(client,"Authorization",authorization);
        esp_http_client_set_post_field(client,batch->body,strlen(batch->body));
        esp_err_t result=esp_http_client_perform(client);int status=esp_http_client_get_status_code(client);esp_http_client_cleanup(client);
        atomic_store(&last_status,result==ESP_OK?status:-2);
        report.http_status=result==ESP_OK?status:0;
        if(result!=ESP_OK || status!=200 || reply->overflow || !acknowledged(batch,reply->data)) {report.kind=result!=ESP_OK?UPLOAD_TRANSPORT_FAILED:UPLOAD_HTTP_FAILED;ESP_LOGW("upload","Delivery not confirmed: transport=%d HTTP=%d",result,status);break;}
        if(!upload_queue_ack(batch)){report.kind=UPLOAD_STORAGE_FAILED;ESP_LOGW("upload","Cannot persist acknowledgement; will replay safely");break;}
        report.acknowledged+=batch->count;
        ESP_LOGI("upload","Server acknowledged %u events",batch->count);
        if(esp_timer_get_time()>=deadline || !upload_queue_read(config->server,batch))break;
    }
    bool external_power;int battery_percent;
    runtime_power(&external_power,&battery_percent);
    ota_check(config->server,authorization,external_power,battery_percent);
    memset(token,0,sizeof(token));memset(authorization,0,sizeof(authorization));
    cellular_disconnect();free(batch);free(reply);
    return report;
}
