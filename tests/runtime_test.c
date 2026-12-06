#include "runtime.h"
#include "storage.h"
#include "nvs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <openssl/hmac.h>

esp_err_t esp_read_mac(uint8_t *mac,int type) {(void)type;memset(mac,0x12,6);return ESP_OK;}
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *handle) {(void)name;(void)mode;*handle=1;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t handle,const char *name,void *out,size_t *size) {(void)handle;(void)name;assert(*size==32);memset(out,0xcd,32);return ESP_OK;}
void nvs_close(nvs_handle_t handle) {(void)handle;}
int uploader_last_status(void) {return 200;}
static tracker_config_t saved;
static int64_t clock_us;
int64_t esp_timer_get_time(void) {return clock_us;}
void esp_fill_random(void *out,size_t n) {static unsigned counter;memset(out,++counter,n);}
esp_err_t config_load(tracker_config_t *c) {*c=saved;return 0;}
bool config_save(const tracker_config_t *c) {saved=*c;return true;}
bool pin_hash(const uint8_t salt[16],const char *pin,uint8_t out[32])
{return PKCS5_PBKDF2_HMAC(pin,(int)strlen(pin),salt,16,10000,EVP_sha256(),32,out)==1;}
bool auth_mac(const uint8_t key[32],const char *text,uint8_t out[32])
{unsigned n;return HMAC(EVP_sha256(),key,32,(const unsigned char *)text,strlen(text),out,&n)!=NULL && n==32;}
static void encode(const uint8_t *bytes,char *hex)
{for(unsigned i=0;i<32;i++)snprintf(hex+i*2,3,"%02x",bytes[i]);}
static void request(const uint8_t key[32],const char *nonce,unsigned seq,const char *command,char *out)
{
    char signed_text[512],hex[65];uint8_t mac[32];
    snprintf(signed_text,sizeof(signed_text),"C\n%s\n%u\n%s",nonce,seq,command);
    assert(auth_mac(key,signed_text,mac));encode(mac,hex);
    snprintf(out,512,"SEC %u %s %s",seq,hex,command);
}
int main(void)
{
    tracker_defaults(&saved);memset(saved.ble_key,0xab,32);runtime_init();
    char reply[512],wire[512],nonce[33];
    runtime_sim_number("+12025550123");
    runtime_ble(1,"IDENTIFY",reply,sizeof(reply));assert(strstr(reply,"id=121212121212 cloud=1 sim_phone=+12025550123"));
    runtime_ble(1,"CLAIM bad",reply,sizeof(reply));assert(strstr(reply,"ERR CHALLENGE"));
    const char *claim="CLAIM 0000000000000000000000000000000000000000000000000000000000000000";
    uint8_t claim_key[32],proof[32];char expected[65];memset(claim_key,0xcd,32);
    assert(auth_mac(claim_key,"spurtrak-claim\n0000000000000000000000000000000000000000000000000000000000000000",proof));encode(proof,expected);
    runtime_ble(1,claim,reply,sizeof(reply));assert(strstr(reply,expected));
    runtime_ble(1,"OWNER SET +12025550123 PIN 87654321",reply,sizeof(reply));assert(strstr(reply,"OK SAVED"));
    runtime_ble(1,claim,reply,sizeof(reply));assert(strstr(reply,"AUTH_REQUIRED"));
    runtime_ble(1,"GET CONFIG",reply,sizeof(reply));assert(strstr(reply,"AUTH_REQUIRED"));
    runtime_ble(1,"CHALLENGE",reply,sizeof(reply));
    assert(strstr(reply,"setup=0"));assert(sscanf(strstr(reply,"nonce="),"nonce=%32s",nonce)==1);
    uint8_t key[32];memcpy(key,saved.ble_key,32);
    request(key,nonce,1,"GET CONFIG",wire);runtime_ble(1,wire,reply,sizeof(reply));assert(strstr(reply," OK rev=1"));
    runtime_ble(1,wire,reply,sizeof(reply));assert(strstr(reply,"AUTH_REQUIRED"));
    request(key,nonce,2,"SET RECORD_INTERVAL 20",wire);wire[strlen(wire)-1]='1';
    runtime_ble(1,wire,reply,sizeof(reply));assert(strstr(reply,"AUTH_FAILED"));assert(saved.record_seconds==10);
    request(saved.pin_hash,nonce,2,"GET BLEKEY",wire);runtime_ble(1,wire,reply,sizeof(reply));assert(strstr(reply,"AUTH_FAILED"));
    request(key,nonce,2,"SET RECORD_INTERVAL 20",wire);runtime_ble(1,wire,reply,sizeof(reply));assert(strstr(reply,"OK SAVED"));assert(saved.record_seconds==20);
    runtime_ble(2,wire,reply,sizeof(reply));assert(strstr(reply,"AUTH_REQUIRED"));
    runtime_ble(2,"CHALLENGE",reply,sizeof(reply));assert(sscanf(strstr(reply,"nonce="),"nonce=%32s",nonce)==1);
    clock_us=1800LL*1000000;request(key,nonce,1,"STATUS",wire);runtime_ble(2,wire,reply,sizeof(reply));assert(strstr(reply,"AUTH_REQUIRED"));
    runtime_sms("+12025550123","GET BLEKEY",reply,sizeof(reply));assert(strstr(reply,"OK ble_key=abab"));
    runtime_sms("+12025550124","AUTH 87654321",reply,sizeof(reply));assert(strstr(reply,"OK AUTH"));
    runtime_sms("+12025550124","GET BLEKEY",reply,sizeof(reply));assert(strstr(reply,"FORBIDDEN"));
    runtime_ble(3,"CHALLENGE",reply,sizeof(reply));assert(sscanf(strstr(reply,"nonce="),"nonce=%32s",nonce)==1);
    request(key,nonce,1,"SET BLE_KEY 00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff",wire);
    runtime_ble(3,wire,reply,sizeof(reply));assert(strstr(reply,"OK SAVED"));
    request(key,nonce,2,"STATUS",wire);runtime_ble(3,wire,reply,sizeof(reply));assert(strstr(reply,"AUTH_FAILED"));
    request(saved.ble_key,nonce,2,"STATUS",wire);runtime_ble(3,wire,reply,sizeof(reply));assert(strstr(reply,"OK setup=0"));
    runtime_server("GET BLEKEY",reply,sizeof(reply));assert(strstr(reply,"ERR UNSUPPORTED"));
    runtime_server("SET RECORD_INTERVAL 30 SEND_INTERVAL 40",reply,sizeof(reply));assert(strstr(reply,"OK settings=1"));assert(saved.record_seconds==30 && saved.send_seconds==40);
    runtime_server("SET RECORD_INTERVAL 30",reply,sizeof(reply));assert(strstr(reply,"OK settings=1"));assert(saved.record_seconds==30);
    runtime_server("SET APN MyAPN APN_USER CaseUser APN_PASS SecretValue",reply,sizeof(reply));assert(strstr(reply,"apn=MyAPN") && strstr(reply,"user=CaseUser") && strstr(reply,"pass_set=1") && !strstr(reply,"SecretValue"));
    runtime_server("GET SETTINGS",reply,sizeof(reply));assert(strstr(reply,"owner=+12025550123") && strstr(reply,"record=30"));
    runtime_server("SET BLE_KEY 001122",reply,sizeof(reply));assert(strstr(reply,"ERR UNSUPPORTED"));
    uint32_t revision=saved.revision;runtime_server("SET RECORD_INTERVAL 35 SEND_INTERVAL 0",reply,sizeof(reply));assert(strstr(reply,"ERR") && saved.revision==revision && saved.record_seconds==30);
    runtime_server("STATUS",reply,sizeof(reply));assert(strstr(reply,"OK setup=0"));
    runtime_battery(3800,50,300,300,false);
    runtime_server("GET SETTINGS",reply,sizeof(reply));assert(strstr(reply,"power=auto") && strstr(reply,"record=300 send=300") && strstr(reply,"battery_percent=50"));
    runtime_server("SET RECORD_INTERVAL 15",reply,sizeof(reply));assert(strstr(reply,"ERR") && saved.revision==revision);
    runtime_server("SET BT OFF SEND_INTERVAL 15",reply,sizeof(reply));assert(strstr(reply,"ERR") && saved.revision==revision);
    runtime_sms("+12025550123","SET SEND_INTERVAL 15",reply,sizeof(reply));assert(strstr(reply,"Ничего не изменено") && saved.revision==revision);
    request(saved.ble_key,nonce,3,"SET RECORD_INTERVAL 15",wire);runtime_ble(3,wire,reply,sizeof(reply));assert(strstr(reply,"ERR") && saved.revision==revision);
    runtime_sms("+12025550123","STATUS",reply,sizeof(reply));assert(strstr(reply,"3800") && strstr(reply,"50%"));
    runtime_battery(3800,50,30,120,false);runtime_server("GET SETTINGS",reply,sizeof(reply));assert(strstr(reply,"record=30 send=120"));
    runtime_battery(284,-1,120,120,true);
    runtime_server("GET SETTINGS",reply,sizeof(reply));
    assert(strstr(reply,"record=120 send=120") && strstr(reply,"external_power=1"));
    runtime_battery(3790,48,900,900,false);runtime_server("GET SETTINGS",reply,sizeof(reply));assert(strstr(reply,"record=900 send=900"));
    runtime_sleep_state_t retained;
    runtime_sms("+12025550124","AUTH 87654321",reply,sizeof(reply));assert(strstr(reply,"OK AUTH"));
    for(unsigned i=0;i<5;i++)runtime_sms("+12025550125","AUTH 000000",reply,sizeof(reply));
    runtime_save_sleep(&retained,300);clock_us=0;runtime_resume_sleep(&retained);
    runtime_sms("+12025550124","STATUS",reply,sizeof(reply));assert(strstr(reply,"Трекер работает"));
    runtime_sms("+12025550125","AUTH 87654321",reply,sizeof(reply));assert(!reply[0]);
    clock_us=1501LL*1000000;runtime_sms("+12025550124","STATUS",reply,sizeof(reply));assert(strstr(reply,"AUTH required"));
    runtime_quiesce();runtime_ble(3,"CHALLENGE",reply,sizeof(reply));assert(strstr(reply,"SLEEPING"));
    puts("PASS: BLE signature, tamper/replay/expiry/reconnect, guest isolation, key rotation");
}
