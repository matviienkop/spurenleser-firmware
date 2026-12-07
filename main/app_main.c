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
#include "upload_queue.h"
#include "retry_policy.h"
#include "battery.h"
#include "firmware_identity.h"
#include "ota.h"
#include "power_policy.h"
#include "motion_policy.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_attr.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>
#include <inttypes.h>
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
static void poll_sms(void)
{
    modem_sms_poll(sms_command);
    if(time(NULL)<1735689600) {
        time_t network_time;
        if(modem_read_time(&network_time)) {
            struct timeval wall={.tv_sec=network_time};
            if(settimeofday(&wall,NULL)==0)ESP_LOGI("clock","Initial UTC time obtained from modem clock");
        }
    }
    bool sim,sms,registered;
    modem_state(&sim,&sms,&registered);
    runtime_modem_state(sim,sms,registered);
}
static atomic_bool preparing_sleep,ble_stopped;
static RTC_DATA_ATTR runtime_sleep_state_t retained_access;
static RTC_DATA_ATTR modem_sleep_state_t retained_sms;
static int battery_mv,battery_level;
static unsigned cycle_seconds,send_seconds;
static bool tracking_moving;
static retry_policy_t upload_retry;
static RTC_DATA_ATTR retry_policy_t retained_retry;
static RTC_DATA_ATTR uint32_t retained_retry_magic;
static power_source_t saved_power,candidate_power;
static uint64_t candidate_power_since;
static uint64_t last_gnss_us;
static unsigned gnss_search_ms,gnss_failures,recovery_count;
static motion_state_t tracking_state;
static char last_fix_utc[24];
static bool journal_ready;
static power_source_t power_source;
static const char *power_source_name(void)
{
    return power_source==POWER_SOURCE_EXTERNAL?"external":power_source==POWER_SOURCE_BATTERY?"battery":"unknown";
}
static const char *source_name(power_source_t source)
{
    return source==POWER_SOURCE_EXTERNAL?"external":source==POWER_SOURCE_BATTERY?"battery":"unknown";
}
static bool diagnostic_event(const char *type,const char *data)
{
    if(!journal_ready)return false;
    char timestamp[32];time_t now=time(NULL);struct tm wall;const char *utc=NULL;
    if(now>=1735689600 && gmtime_r(&now,&wall)){strftime(timestamp,sizeof(timestamp),"%Y-%m-%dT%H:%M:%SZ",&wall);utc=timestamp;}
    bool ok=journal_append("device",type,utc,data);
    if(!ok)ESP_LOGW("diagnostics","Cannot persist event type=%s",type);
    return ok;
}
static void observe_power(void)
{
    if(!journal_ready || power_source==POWER_SOURCE_UNKNOWN)return;
    uint64_t now=esp_timer_get_time();
    if(candidate_power!=power_source) {candidate_power=power_source;candidate_power_since=now;}
    if(saved_power==power_source || now-candidate_power_since<3000000)return;
    if(saved_power!=POWER_SOURCE_UNKNOWN) {
        char data[160];snprintf(data,sizeof(data),"{\"from\":\"%s\",\"to\":\"%s\",\"battery_mv\":%d,\"battery_percent\":%d}",
            source_name(saved_power),source_name(power_source),battery_mv,battery_level);
        if(!diagnostic_event("power_change",data))return;
    }
    saved_power=power_source;
    nvs_handle_t cache;
    if(nvs_open("diagnostics",NVS_READWRITE,&cache)==ESP_OK) {
        nvs_set_u8(cache,"power",(uint8_t)saved_power);nvs_commit(cache);nvs_close(cache);
    }
}
static void sample_battery(void)
{
    power_source_t previous_source=power_source;
    unsigned previous_cycle=cycle_seconds;
    power_reading_t first=battery_read();
    vTaskDelay(pdMS_TO_TICKS(100));
    power_reading_t reading=battery_read();
    power_source=first.source==reading.source?reading.source:POWER_SOURCE_UNKNOWN;
    battery_mv=reading.millivolts;battery_level=reading.percent;
    tracking_moving=tracking_state==MOTION_MOVING;
    cycle_seconds=power_record_interval(power_source,battery_level,tracking_moving);
    send_seconds=power_send_interval(power_source,battery_level,tracking_moving);
    runtime_battery(battery_mv,battery_level,cycle_seconds,send_seconds,power_source==POWER_SOURCE_EXTERNAL);
    if(previous_cycle!=cycle_seconds || previous_source!=power_source)ESP_LOGI("power","Source=%s; ADC=%d mV; estimate=%d%% valid=%u; cycle=%u seconds",
        power_source_name(),battery_mv,battery_level,reading.measurement_valid,cycle_seconds);
    observe_power();
}
static void sleep_until_next_cycle(uint64_t started)
{
    sample_battery();
    if(!power_should_sleep(power_source))return;
    atomic_store(&preparing_sleep,true);
    while(!atomic_load(&ble_stopped))vTaskDelay(pdMS_TO_TICKS(20));
    runtime_quiesce();
    bool off=modem_power_off();
    ESP_LOGI("power","Modem power off confirmed=%u",off);
    uart_driver_delete(UART_NUM_1);
    gpio_set_direction(GPIO_NUM_27,GPIO_MODE_INPUT);
    gpio_set_level(GPIO_NUM_4,0);gpio_set_direction(GPIO_NUM_4,GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_NUM_25,0);gpio_set_direction(GPIO_NUM_25,GPIO_MODE_OUTPUT);
    gpio_hold_en(GPIO_NUM_4);gpio_hold_en(GPIO_NUM_25);gpio_deep_sleep_hold_en();
    sample_battery();
    if(!power_should_sleep(power_source)) {
        ESP_LOGI("power","External power connected during shutdown; restarting awake");
        esp_restart();
    }
    uint64_t delay=cycle_sleep_us(cycle_seconds,esp_timer_get_time()-started);
    retained_retry=upload_retry;
    retained_retry.next_us=retry_after_sleep(&upload_retry,esp_timer_get_time(),delay);
    retained_retry_magic=0x53505239;
    char sleep_data[120];snprintf(sleep_data,sizeof(sleep_data),"{\"stage\":\"sleep\",\"seconds\":%u,\"modem_off\":%s}",(unsigned)(delay/1000000),off?"true":"false");
    diagnostic_event("diagnostics",sleep_data);
    journal_ready=false;journal_close();
    runtime_save_sleep(&retained_access,(delay+999999)/1000000);
    modem_save_sleep(&retained_sms,(delay+999999)/1000000);
    ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(delay));
    ESP_LOGI("power","Deep sleep for %llu seconds; timer wake; interval=%u",(unsigned long long)(delay/1000000),cycle_seconds);
    esp_deep_sleep_start();
}
static const char *tracking_name(void)
{
    if(!power_motion_enabled(power_source,battery_level))return "energy_save";
    if(tracking_state==MOTION_MOVING)return "moving";
    return tracking_state==MOTION_STATIONARY?"stationary":"unknown";
}
static bool read_fresh_fix(tracker_fix_t *fix)
{
    if(!modem_read_fix(fix) || fix->hdop>5 || !strcmp(last_fix_utc,fix->utc))return false;
    snprintf(last_fix_utc,sizeof(last_fix_utc),"%s",fix->utc);
    last_gnss_us=esp_timer_get_time();
    return true;
}
static void record_position(const tracker_fix_t *fix)
{
    struct tm utc={0};
    if(sscanf(fix->utc,"%4d%2d%2d%2d%2d%2d",&utc.tm_year,&utc.tm_mon,&utc.tm_mday,&utc.tm_hour,&utc.tm_min,&utc.tm_sec)==6 && utc.tm_year>=2025) {
        utc.tm_year-=1900;utc.tm_mon--;struct timeval wall={.tv_sec=mktime(&utc)};settimeofday(&wall,NULL);
    }
    char data[320];
    snprintf(data,sizeof(data),"{\"latitude\":%.6f,\"longitude\":%.6f,\"speed_kmh\":%.3f,\"valid\":true,\"battery_mv\":%d,\"battery_percent\":%d,\"cycle_seconds\":%u,\"power_source\":\"%s\",\"tracking_mode\":\"%s\",\"send_seconds\":%u,\"hdop\":%.1f}",
        fix->latitude,fix->longitude,fix->speed_kmh,battery_mv,battery_level,cycle_seconds,power_source_name(),tracking_name(),send_seconds,fix->hdop);
    if(!journal_append("gnss","position",fix->utc,data))ESP_LOGE("tracker","Position journal write failed");
    runtime_fix(fix);
}
static void record_battery(bool found)
{
    char data[256];
    snprintf(data,sizeof(data),"{\"battery_mv\":%d,\"battery_percent\":%d,\"cycle_seconds\":%u,\"fix\":%s,\"power_source\":\"%s\",\"tracking_mode\":\"%s\",\"send_seconds\":%u}",
        battery_mv,battery_level,cycle_seconds,found?"true":"false",power_source_name(),tracking_name(),send_seconds);
    char timestamp[32];time_t now=time(NULL);struct tm wall;
    const char *utc=NULL;
    if(now>=1735689600 && gmtime_r(&now,&wall)){strftime(timestamp,sizeof(timestamp),"%Y-%m-%dT%H:%M:%SZ",&wall);utc=timestamp;}
    if(!journal_append("device","battery",utc,data))ESP_LOGE("tracker","Battery journal write failed");
    storage_status();
}
static void send_pending(void)
{
    if(runtime_settings_report_poll())upload_retry.next_us=0;
    uint64_t now=esp_timer_get_time();
    if(!retry_due(&upload_retry,now))return;
    tracker_config_t config=runtime_config();
    modem_diagnostics_t modem;modem_diagnostics(&modem);
    upload_queue_stats_t queue={0};bool queue_ok=upload_queue_stats(config.server,10000,&queue);
    char data[360];
    snprintf(data,sizeof(data),"{\"stage\":\"upload\",\"gnss_search_ms\":%u,\"gnss_failures\":%u,\"fix_age_s\":%d,\"at_timeouts\":%u,\"at_errors\":%u,\"modem_error\":%d,\"rssi\":%d,\"queue_records\":%u,\"queue_bytes\":%" PRIu64 ",\"queue_valid\":%s,\"queue_truncated\":%s}",
        gnss_search_ms,gnss_failures,last_gnss_us?(int)((now-last_gnss_us)/1000000):-1,modem.at_timeouts,modem.at_errors,modem.last_error_code,modem.signal_rssi,
        queue.pending_records,queue.pending_bytes,queue_ok?"true":"false",queue.truncated?"true":"false");
    diagnostic_event("diagnostics",data);
    upload_result_t result=uploader_run(&config);
    unsigned wait=send_seconds;
    bool sim,sms,registered;modem_state(&sim,&sms,&registered);
    bool link_failure=result.kind==UPLOAD_CONNECT_FAILED || (result.kind==UPLOAD_TRANSPORT_FAILED && !registered);
    if(result.kind==UPLOAD_SUCCESS)retry_succeeded(&upload_retry,now,send_seconds);
    else if(result.kind!=UPLOAD_SKIPPED)wait=retry_failed(&upload_retry,esp_timer_get_time(),send_seconds,link_failure);
    else upload_retry.next_us=esp_timer_get_time()+(uint64_t)send_seconds*1000000;
    snprintf(data,sizeof(data),"{\"result\":%u,\"http_status\":%d,\"acknowledged\":%u,\"failures\":%u,\"next_retry_seconds\":%u}",
        (unsigned)result.kind,result.http_status,result.acknowledged,upload_retry.failures,wait);
    diagnostic_event("upload_status",data);
    unsigned stage=link_failure?retry_recovery_stage(&upload_retry):0;
    if(stage) {
        recovery_count++;
        snprintf(data,sizeof(data),"{\"stage\":%u,\"phase\":\"start\",\"attempt\":%u}",stage,recovery_count);diagnostic_event("modem_recovery",data);
        bool responsive=modem_recover(stage);
        snprintf(data,sizeof(data),"{\"stage\":%u,\"phase\":\"complete\",\"attempt\":%u,\"at_ready\":%s}",stage,recovery_count,responsive?"true":"false");diagnostic_event("modem_recovery",data);
    }
}
static void sync_settings(void)
{
    static uint64_t next_poll;
    uint64_t now=esp_timer_get_time();
    if(now<next_poll)return;
    next_poll=now+1000000;
    if(runtime_settings_report_poll()) {
        upload_retry.next_us=0;
        send_pending();
    }
}
static bool follow_motion(const tracker_fix_t *first,uint64_t *cycle_started)
{
    motion_tracker_t motion;motion_reset(&motion);
    uint64_t now=esp_timer_get_time(),probe_started=now,last_good=now,last_sample=now;
    uint64_t next_sample=now+30000000,next_upload=now+120000000,next_sms=now+15000000;
    motion_observe(&motion,now,true,first->latitude,first->longitude,first->speed_kmh);
    tracker_fix_t pending[4];unsigned pending_count=0;
    bool found=true,was_moving=false,continuous=power_source==POWER_SOURCE_EXTERNAL;
    uint64_t unknown_since=0;
    for(;;) {
        sync_settings();
        sample_battery();
        now=esp_timer_get_time();
        if(power_source==POWER_SOURCE_UNKNOWN) {
            if(!unknown_since)unknown_since=now;
            if(now-unknown_since<3000000) {vTaskDelay(pdMS_TO_TICKS(200));continue;}
        } else unknown_since=0;
        if(!power_motion_enabled(power_source,battery_level))break;
        if(power_source!=POWER_SOURCE_EXTERNAL && tracking_state==MOTION_STATIONARY)break;
        continuous=continuous || power_source==POWER_SOURCE_EXTERNAL;
        if(now>=next_sample) {
            tracker_fix_t fix={0};found=read_fresh_fix(&fix);
            last_sample=esp_timer_get_time();
            // Skip missed deadlines after a blocking modem operation, never invent catch-up points.
            next_sample+=((last_sample-next_sample)/30000000+1)*30000000;
            motion_state_t previous=tracking_state;
            tracking_state=motion_observe(&motion,last_sample,found,fix.latitude,fix.longitude,fix.speed_kmh);
            tracking_moving=tracking_state==MOTION_MOVING;
            sample_battery();
            if(found) {
                last_good=last_sample;
                if(tracking_moving || power_source==POWER_SOURCE_EXTERNAL) {
                    for(unsigned i=0;i<pending_count;i++)record_position(&pending[i]);
                    pending_count=0;
                    record_position(&fix);was_moving=was_moving || tracking_moving;
                } else if(tracking_state==MOTION_STATIONARY) {
                    if(was_moving)record_position(&fix);
                } else if(pending_count<sizeof(pending)/sizeof(pending[0]))pending[pending_count++]=fix;
            }
            if(previous!=tracking_state)ESP_LOGI("motion","State=%s; record=%u send=%u seconds",tracking_name(),cycle_seconds,send_seconds);
            if(tracking_state==MOTION_STATIONARY && power_source!=POWER_SOURCE_EXTERNAL)break;
        }
        now=esp_timer_get_time();
        if(power_source==POWER_SOURCE_EXTERNAL && now-last_good>=120000000) {tracking_state=MOTION_UNKNOWN;motion_reset(&motion);}
        if(power_source!=POWER_SOURCE_EXTERNAL && (now-last_good>=120000000 || (!was_moving && now-probe_started>=120000000))) {
            tracking_state=MOTION_UNKNOWN;
            ESP_LOGI("motion","Observation inconclusive; returning to periodic checks");
            break;
        }
        if((tracking_moving || power_source==POWER_SOURCE_EXTERNAL) && now>=next_upload) {
            next_upload=now+120000000;
            record_battery(found);
            send_pending();
            continue;
        }
        if(now>=next_sms) {poll_sms();next_sms=esp_timer_get_time()+15000000;}
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    if(was_moving || continuous)*cycle_started=last_sample;
    sample_battery();
    return found;
}
static void modem_task(void *arg)
{
    (void)arg;
    uint64_t started=0;
    bool ready=false;
    tracker_config_t config=runtime_config();
    bool commissioning=!config.phones[0][0];
    bool timer_wake=(esp_sleep_get_wakeup_causes() & (1ULL<<ESP_SLEEP_WAKEUP_TIMER))!=0;
    int64_t grace=timer_wake?0:120000000;
    for(;;) {
        tracking_moving=false;tracking_state=MOTION_UNKNOWN;
        sample_battery();
        if(!ready)ready=modem_start()==ESP_OK;
        ota_confirm_running(journal_ready && ready);
        uint64_t search_started=esp_timer_get_time();
        uint64_t deadline=search_started+120000000;
        tracker_fix_t fix={0};bool found=false;
        if(ready) {
            uint64_t next_sms=0;
            while((uint64_t)esp_timer_get_time()<deadline) {
                sync_settings();
                if(read_fresh_fix(&fix)) {found=true;break;}
                if((uint64_t)esp_timer_get_time()>=next_sms) {
                    poll_sms();next_sms=esp_timer_get_time()+15000000;
                }
                vTaskDelay(pdMS_TO_TICKS(2000));
            }
        }
        gnss_search_ms=(unsigned)((esp_timer_get_time()-search_started)/1000);
        if(!found)gnss_failures++;
        sample_battery();
        if(found) {
            record_position(&fix);
            if(power_motion_enabled(power_source,battery_level))found=follow_motion(&fix,&started);
        }
        record_battery(found);
        if(ready) {
            poll_sms();
            send_pending();
        }
        // OTA and upload finish before this task can enter the sleep path.
        uint64_t next_sms=0;
        for(;;) {
            sync_settings();
            sample_battery();
            uint64_t now_us=esp_timer_get_time();
            config=runtime_config();
            if(!config.phones[0][0])commissioning=true;
            else if(commissioning) {commissioning=false;grace=now_us+120000000;}
            power_cycle_action_t action=power_cycle_action(power_source,commissioning,now_us<(uint64_t)grace,
                now_us-started,battery_level);
            if(action==POWER_CYCLE_SLEEP) {sleep_until_next_cycle(started);continue;}
            if(action==POWER_CYCLE_MEASURE)break;
            if(ready && now_us>=next_sms) {poll_sms();next_sms=esp_timer_get_time()+15000000;}
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        started=esp_timer_get_time();
    }
}
void app_main(void)
{
    setenv("TZ","UTC0",1);tzset();
    ESP_ERROR_CHECK(nvs_flash_init());
    ota_boot_check();
    bootloader_random_enable();
    runtime_init();
    if(esp_sleep_get_wakeup_causes() & (1ULL<<ESP_SLEEP_WAKEUP_TIMER)) {
        runtime_resume_sleep(&retained_access);modem_resume_sleep(&retained_sms);
        if(retained_retry_magic==0x53505239) {upload_retry=retained_retry;upload_retry.next_us+=esp_timer_get_time();}
    }
    gpio_deep_sleep_hold_dis();gpio_hold_dis(GPIO_NUM_4);gpio_hold_dis(GPIO_NUM_25);
    sample_battery();
    journal_ready=journal_mount()==ESP_OK;
    nvs_handle_t diagnostic_cache;uint8_t previous_power=0;
    if(nvs_open("diagnostics",NVS_READONLY,&diagnostic_cache)==ESP_OK) {
        if(nvs_get_u8(diagnostic_cache,"power",&previous_power)==ESP_OK && previous_power<=POWER_SOURCE_EXTERNAL)saved_power=(power_source_t)previous_power;
        nvs_close(diagnostic_cache);
    }
    char boot_data[256];
    snprintf(boot_data,sizeof(boot_data),"{\"firmware\":\"%s\",\"board_id\":\"%s\",\"release\":%u,\"reset_reason\":%u,\"wakeup_causes\":%llu}",
        TRACKER_FIRMWARE_VERSION,TRACKER_BOARD_ID,TRACKER_FIRMWARE_RELEASE,(unsigned)esp_reset_reason(),(unsigned long long)esp_sleep_get_wakeup_causes());
    if(!journal_ready || !journal_append("device","boot",NULL,boot_data))
        ESP_LOGE("tracker","Boot journal write failed");
    storage_status();
    bootloader_random_disable();
    ESP_LOGI("tracker","Firmware %s; board=%s; storage=%s; automatic power and OTA enabled",TRACKER_FIRMWARE_VERSION,TRACKER_BOARD_ID,journal_backend());
    if(xTaskCreate(modem_task,"modem",16384,NULL,4,NULL)!=pdPASS) abort();
    bool running=false;
    uint64_t stop_at=0;
    for(;;) {
        if(atomic_load(&preparing_sleep)) {
            if(running)tracker_ble_stop();
            atomic_store(&ble_stopped,true);
            vTaskDelete(NULL);
        }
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
