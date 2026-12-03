#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "nvs_flash.h"
#include "bootloader_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "storage.h"
#include "modem.h"
#include "runtime.h"
#include "ble_transport.h"
#include "uploader.h"
#include <stdlib.h>
#include <time.h>
#include <sys/time.h>
#include "psa/crypto.h"

bool modem_store_sms(const char *pdu)
{
    size_t length=strlen(pdu);if(!length || length>512 || (length&1))return false;
    char normalized[513];for(size_t i=0;i<=length;i++)normalized[i]=(pdu[i]>='a' && pdu[i]<='f')?pdu[i]-32:pdu[i];
    uint8_t hash[32];size_t written=0;if(psa_crypto_init()!=PSA_SUCCESS || psa_hash_compute(PSA_ALG_SHA_256,(const uint8_t *)normalized,length,hash,sizeof(hash),&written)!=PSA_SUCCESS)return false;
    char id[65];for(unsigned i=0;i<32;i++)snprintf(id+2*i,3,"%02x",hash[i]);
    unsigned total=(length+119)/120;
    for(unsigned part=0;part<total;part++) {
        char data[256];snprintf(data,sizeof(data),"{\"message_id\":\"%s\",\"part\":%u,\"total\":%u,\"pdu\":\"%.*s\"}",id,part,total,120,normalized+120*part);
        if(!journal_append("modem","sms_part",NULL,data))return false;
    }
    return true;
}

static void storage_status(void)
{
    const char *backend=journal_backend();
    runtime_storage(!strcmp(backend,"sd"),!strcmp(backend,"flash"));
}
static void sms_command(const char *phone,const char *command,char *reply,unsigned capacity)
{
    bool sim,sms,registered;
    modem_state(&sim,&sms,&registered);
    runtime_modem_state(sim,sms,registered);
    runtime_sms(phone,command,reply,capacity);
}
static void modem_task(void *arg)
{
    (void)arg;
    while(modem_start()!=ESP_OK) {
        ESP_LOGW("tracker","Modem not ready; retry in 10 seconds");
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
    uint64_t last_fix=0,next_sms=0,last_upload=0;
    bool sampled=false,uploaded=false;
    for(;;) {
        uint64_t now=esp_timer_get_time()/1000000;
        tracker_config_t config=runtime_config();
        if(!sampled || now>=last_fix+config.record_seconds) {
            last_fix=now;sampled=true;
            tracker_fix_t fix;
            if(modem_read_fix(&fix)) {
                struct tm utc={0};
                if(sscanf(fix.utc,"%4d%2d%2d%2d%2d%2d",&utc.tm_year,&utc.tm_mon,&utc.tm_mday,&utc.tm_hour,&utc.tm_min,&utc.tm_sec)==6 && utc.tm_year>=2025) {
                    utc.tm_year-=1900;utc.tm_mon--;struct timeval wall={.tv_sec=mktime(&utc)};settimeofday(&wall,NULL);
                }
                char data[160];
                snprintf(data,sizeof(data),"{\"latitude\":%.6f,\"longitude\":%.6f,\"speed_kmh\":%.3f,\"valid\":true}",
                         fix.latitude,fix.longitude,fix.speed_kmh);
                if(!journal_append("gnss","position",fix.utc,data)) ESP_LOGE("tracker","Position journal write failed");
                storage_status();
                runtime_fix(&fix);
            }
        }
        if(now>=next_sms) {
            modem_sms_poll(sms_command);
            bool sim,sms,registered;
            modem_state(&sim,&sms,&registered);runtime_modem_state(sim,sms,registered);
            next_sms=esp_timer_get_time()/1000000+5;
        }
        if(!uploaded || now>=last_upload+config.send_seconds) {
            uploader_run(&config);
            last_upload=esp_timer_get_time()/1000000;uploaded=true;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
void app_main(void)
{
    setenv("TZ","UTC0",1);tzset();
    ESP_ERROR_CHECK(nvs_flash_init());
    bootloader_random_enable();
    runtime_init();
    if(journal_mount()!=ESP_OK || !journal_append("device","boot",NULL,"{\"firmware\":\"0.4.1\"}"))
        ESP_LOGE("tracker","Boot journal write failed");
    storage_status();
    bootloader_random_disable();
    ESP_LOGI("tracker","Firmware 0.4.1; storage=%s; SMS and BLE enabled; HTTPS upload enabled",journal_backend());
    if(xTaskCreate(modem_task,"modem",16384,NULL,4,NULL)!=pdPASS) abort();
    bool running=false;
    uint64_t stop_at=0;
    for(;;) {
        tracker_config_t config=runtime_config();
        if(config.bluetooth && !running) {
            if(tracker_ble_start()==ESP_OK) running=true;
            else ESP_LOGE("tracker","BLE start failed");
        }
        if(!config.bluetooth && running) {
            if(!stop_at) stop_at=esp_timer_get_time()/1000+2000;
            if((uint64_t)(esp_timer_get_time()/1000)>=stop_at) {tracker_ble_stop();running=false;stop_at=0;}
        } else stop_at=0;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}
