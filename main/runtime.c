#include "runtime.h"
#include "storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include "esp_random.h"
#include "esp_mac.h"
#include "nvs.h"
#include "uploader.h"
#include "settings_report.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static tracker_t tracker;
static SemaphoreHandle_t lock;
static uint32_t ble_session;
static uint64_t ble_until, ble_sequence, block_until;
static unsigned failures;
static char nonce[33];
static char device_id[13], sim_number[17];
static uint8_t claim_key[32];
static bool provisioned,quiesced;
static bool boot_report_checked;
static bool server_snapshot_for(tracker_t *source,char *reply,unsigned capacity);
static bool runtime_save_config(const tracker_config_t *config)
{
    tracker_t *candidate=malloc(sizeof(*candidate));
    char *snapshot=malloc(SETTINGS_REPORT_MAX_BYTES+1);
    if(!candidate || !snapshot){free(candidate);free(snapshot);return false;}
    memcpy(candidate,&tracker,sizeof(*candidate));candidate->config=*config;
    bool ok=server_snapshot_for(candidate,snapshot,SETTINGS_REPORT_MAX_BYTES+1) && settings_report_save_config(config,snapshot);
    free(snapshot);free(candidate);return ok;
}
static void hex(const uint8_t *bytes,size_t n,char *out)
{
    for(size_t i=0;i<n;i++) snprintf(out+i*2,3,"%02x",bytes[i]);
}
void runtime_init(void)
{
    lock=xSemaphoreCreateMutex();
    assert(lock);
    ESP_ERROR_CHECK(config_load(&tracker.config));
    tracker.save=runtime_save_config;tracker.hash=pin_hash;
    uint8_t mac[6]; ESP_ERROR_CHECK(esp_read_mac(mac,ESP_MAC_WIFI_STA));hex(mac,6,device_id);
    nvs_handle_t credentials;
    if(nvs_open("cloud",NVS_READONLY,&credentials)==ESP_OK) {
        size_t size=sizeof(claim_key);
        provisioned=nvs_get_blob(credentials,"claim_key",claim_key,&size)==ESP_OK && size==sizeof(claim_key);
        nvs_close(credentials);
    }
}
void runtime_quiesce(void)
{
    xSemaphoreTake(lock,portMAX_DELAY);quiesced=true;xSemaphoreGive(lock);
}
void runtime_power(bool *external_power,int *battery_percent)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    *external_power=tracker.external_power;*battery_percent=tracker.battery_percent;
    xSemaphoreGive(lock);
}
void runtime_battery(int mv,int percent,unsigned seconds,unsigned send_seconds,bool external_power)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    tracker.external_power=external_power;tracker.automatic_power=true;tracker.battery_mv=mv;tracker.battery_percent=percent;tracker.cycle_seconds=seconds;tracker.send_cycle_seconds=send_seconds;
    xSemaphoreGive(lock);
}
tracker_config_t runtime_config(void)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    tracker_config_t c=tracker.config;
    xSemaphoreGive(lock);return c;
}
bool runtime_settings_report_poll(void)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    if(!boot_report_checked) {
        char *snapshot=malloc(SETTINGS_REPORT_MAX_BYTES+1);
        if(snapshot) {
            boot_report_checked=server_snapshot_for(&tracker,snapshot,SETTINGS_REPORT_MAX_BYTES+1) &&
                settings_report_boot(&tracker.config,snapshot);
            free(snapshot);
        }
    }
    bool expedited=settings_report_poll();
    xSemaphoreGive(lock);return expedited;
}
void runtime_storage(bool sd, bool flash)
{
    xSemaphoreTake(lock,portMAX_DELAY);tracker.sd_ready=sd;tracker.flash_ready=flash;xSemaphoreGive(lock);
}
void runtime_modem_state(bool sim,bool sms,bool registered)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    tracker.sim_ready=sim;tracker.sms_ready=sms;tracker.registered=registered;
    xSemaphoreGive(lock);
}
void runtime_fix(const tracker_fix_t *fix)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    tracker.fix_valid=true;tracker.fix_at=esp_timer_get_time()/1000000;
    tracker.latitude=fix->latitude;tracker.longitude=fix->longitude;
    strcpy(tracker.utc,fix->utc);
    xSemaphoreGive(lock);
}
void runtime_sms(const char *phone,const char *command,char *reply,unsigned capacity)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    tracker_command(&tracker,(tracker_origin_t){CHANNEL_SMS,phone,false},esp_timer_get_time()/1000000,command,reply,capacity);
    xSemaphoreGive(lock);
}
void runtime_sim_number(const char *number)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    snprintf(sim_number,sizeof(sim_number),"%s",number);
    xSemaphoreGive(lock);
}
static void ble_command(bool authenticated,uint64_t now,const char *command,char *reply,unsigned capacity)
{
    if(!strcmp(command,"IDENTIFY")) {
        snprintf(reply,capacity,"OK id=%s cloud=%u sim_phone=%s upload=1",device_id,provisioned,sim_number[0]?sim_number:"-");
    } else if(!strcmp(command,"GET CLOUD")) {
        snprintf(reply,capacity,"OK upload=1 status=%d",uploader_last_status());
    } else if(!strncmp(command,"CLAIM ",6)) {
        const char *challenge=command+6;
        if(!provisioned) {snprintf(reply,capacity,"ERR NOT_PROVISIONED");return;}
        if(strlen(challenge)!=64 || strspn(challenge,"0123456789abcdef")!=64) {snprintf(reply,capacity,"ERR CHALLENGE");return;}
        char message[96],proof[65];uint8_t mac[32];
        snprintf(message,sizeof(message),"spurtrak-claim\n%s",challenge);
        if(!auth_mac(claim_key,message,mac)) {snprintf(reply,capacity,"ERR CRYPTO");return;}
        hex(mac,32,proof);snprintf(reply,capacity,"OK proof=%s",proof);
    } else tracker_command(&tracker,(tracker_origin_t){CHANNEL_BLE,NULL,authenticated},now,command,reply,capacity);
}
void runtime_ble(uint32_t session,const char *command,char *reply,unsigned capacity)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    uint64_t now=esp_timer_get_time()/1000000;
    reply[0]=0;
    if(quiesced) {snprintf(reply,capacity,"ERR SLEEPING");goto end;}
    if(!tracker.config.bluetooth) {snprintf(reply,capacity,"ERR BLE_OFF");goto end;}
    if(session!=ble_session) {ble_session=session;ble_until=0;ble_sequence=0;nonce[0]=0;}
    if(!strcmp(command,"CHALLENGE")) {
        uint8_t random[16];char salt[33];
        esp_fill_random(random,sizeof(random));hex(random,16,nonce);hex(tracker.config.salt,16,salt);
        ble_until=now+1800;ble_sequence=0;
        snprintf(reply,capacity,"HELLO setup=%u salt=%s nonce=%s auth=key",
                 !tracker.config.phones[0][0],salt,nonce);
        goto end;
    }
    if(!tracker.config.phones[0][0]) {
        ble_command(false,now,command,reply,capacity);
        goto end;
    }
    if(now<block_until) {snprintf(reply,capacity,"ERR AUTH_BLOCKED");goto end;}
    uint64_t seq;char signature[65];int offset=0;
    if(sscanf(command,"SEC %" SCNu64 " %64[0123456789abcdef] %n",&seq,signature,&offset)!=2 ||
       !offset || strlen(signature)!=64 || !command[offset] || seq<=ble_sequence ||
       !nonce[0] || now>=ble_until) {snprintf(reply,capacity,"ERR AUTH_REQUIRED");goto end;}
    char signed_text[768],expected[65];uint8_t mac[32]={0},key[32];
    memcpy(key,tracker.config.ble_key,32);
    snprintf(signed_text,sizeof(signed_text),"C\n%s\n%" PRIu64 "\n%s",nonce,seq,command+offset);
    bool ok=auth_mac(key,signed_text,mac);hex(mac,32,expected);
    unsigned diff=0;for(unsigned i=0;i<64;i++) diff|=expected[i]^signature[i];
    if(!ok || diff) {
        if(++failures>=5) {block_until=now+1800;failures=0;}
        snprintf(reply,capacity,"ERR AUTH_FAILED");goto end;
    }
    failures=0;ble_sequence=seq;
    char result[400];
    ble_command(true,now,command+offset,result,sizeof(result));
    snprintf(signed_text,sizeof(signed_text),"R\n%s\n%" PRIu64 "\n%s",nonce,seq,result);
    if(auth_mac(key,signed_text,mac)) {
        hex(mac,32,expected);
        snprintf(reply,capacity,"SEC %" PRIu64 " %s %s",seq,expected,result);
    } else snprintf(reply,capacity,"ERR CRYPTO");
    memset(key,0,sizeof(key));
end:
    xSemaphoreGive(lock);
}

static bool remote_allowed(const char *command)
{
    if(!strcmp(command,"STATUS") || !strcmp(command,"LOC") || !strcmp(command,"GET CONFIG") || !strcmp(command,"GET NETWORK") || !strcmp(command,"GET PHONES") || !strcmp(command,"GET SETTINGS"))return true;
    if(strncmp(command,"SET ",4) || strlen(command)>=TRACKER_COMMAND_SIZE)return false;
    char copy[TRACKER_COMMAND_SIZE];strcpy(copy,command+4);char *state=NULL;
    const char *names[]={"OWNER","PIN","PHONE2","PHONE3","PHONE4","PHONE5","RECORD_INTERVAL","SEND_INTERVAL","BT","ROAMING","APN","APN_USER","APN_PASS","SERVER"};
    unsigned pairs=0;
    for(char *name=strtok_r(copy," ",&state);name;name=strtok_r(NULL," ",&state)) {
        bool found=false;for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);i++)if(!strcmp(name,names[i]))found=true;
        if(!found || !strtok_r(NULL," ",&state))return false;
        pairs++;
    }
    return pairs>0;
}
static bool server_snapshot_for(tracker_t *source,char *reply,unsigned capacity)
{
    char config[256],network[320],phones[160];
    tracker_origin_t origin={CHANNEL_SERVER,NULL,true};uint64_t now=esp_timer_get_time()/1000000;
    tracker_command(source,origin,now,"GET CONFIG",config,sizeof(config));
    tracker_command(source,origin,now,"GET NETWORK",network,sizeof(network));
    tracker_command(source,origin,now,"GET PHONES",phones,sizeof(phones));
    int n=snprintf(reply,capacity,"OK settings=1 %s %s %s",config+3,network+3,phones+3);
    return n>=0 && (unsigned)n<capacity && strlen(config)<sizeof(config)-1 && strlen(network)<sizeof(network)-1 && strlen(phones)<sizeof(phones)-1;
}
void runtime_server(const char *command,char *reply,unsigned capacity)
{
    if(!remote_allowed(command)){snprintf(reply,capacity,"ERR UNSUPPORTED_COMMAND");return;}
    xSemaphoreTake(lock,portMAX_DELAY);
    if(!strcmp(command,"GET SETTINGS"))server_snapshot_for(&tracker,reply,capacity);
    else {
        tracker_command(&tracker,(tracker_origin_t){CHANNEL_SERVER,NULL,true},esp_timer_get_time()/1000000,command,reply,capacity);
        if(!strncmp(command,"SET ",4) && !strncmp(reply,"OK SAVED",8))server_snapshot_for(&tracker,reply,capacity);
    }
    xSemaphoreGive(lock);
}

static uint64_t after_sleep(uint64_t deadline,uint64_t wake)
{return deadline>wake?deadline-wake:0;}
void runtime_save_sleep(runtime_sleep_state_t *state,unsigned sleep_seconds)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    uint64_t wake=esp_timer_get_time()/1000000+sleep_seconds;
    memcpy(state->guests,tracker.guests,sizeof(state->guests));
    for(unsigned i=0;i<TRACKER_GUESTS;i++) {
        state->guests[i].expires=after_sleep(state->guests[i].expires,wake);
        state->guests[i].blocked_until=after_sleep(state->guests[i].blocked_until,wake);
        state->guests[i].prompt_after=after_sleep(state->guests[i].prompt_after,wake);
    }
    state->auth_window=after_sleep(tracker.auth_window,wake);state->auth_attempts=tracker.auth_attempts;
    state->block_until=after_sleep(block_until,wake);state->failures=failures;
    xSemaphoreGive(lock);
}
void runtime_resume_sleep(const runtime_sleep_state_t *state)
{
    xSemaphoreTake(lock,portMAX_DELAY);
    memcpy(tracker.guests,state->guests,sizeof(tracker.guests));
    tracker.auth_window=state->auth_window;tracker.auth_attempts=state->auth_attempts;
    block_until=state->block_until;failures=state->failures;
    xSemaphoreGive(lock);
}
