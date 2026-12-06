#include "modem.h"
#include "runtime.h"
#include "gnss_fields.h"
#include <math.h>
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>
#include <strings.h>
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include "sms_pdu.h"
#include "esp_log.h"

static char response[2048];
static char pdu[513];
static int sms_indices[16];
static unsigned sms_count;
static bool ready_sim, ready_sms, network;
static bool waiting_pdu;
static char line[640];
static size_t line_used;
static bool line_overflow;
static int transaction_result;
static bool saw_prompt;
static bool awaiting_terminal;
static bool powered_down;
static uint64_t budget_until;
static unsigned sent;
static int delete_pending=-1;
static unsigned at_timeouts, at_errors;
static int last_error_code, signal_rssi=-1;
static bool gnss_enabled;

static bool sms_public_text(const char *text)
{
    return !strcasecmp(text,"STATUS") || !strcasecmp(text,"LOC") || !strcasecmp(text,"HELP");
}


static bool sms_known_command(const char *text)
{
    const char *names[]={"STATUS","LOC","HELP","AUTH","LOGOUT","OWNER","PIN","SET","BT","PHONE","GET","UPLOAD"};
    while(isspace((unsigned char)*text))text++;
    size_t n=strcspn(text," \t\r\n");
    for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);i++)if(strlen(names[i])==n && !strncasecmp(names[i],text,n))return true;
    return false;
}

static void received_line(void)
{
    line[line_used] = 0;
    if (!strcmp(line,"NORMAL POWER DOWN")) {powered_down=true;transaction_result=1;}
    else if (!strcmp(line, "OK") || !strncmp(line,"CONNECT",7)) transaction_result = 1;
    else if (!strcmp(line,"NO CARRIER")) transaction_result = -1;
    else if (!strcmp(line, "ERROR") || !strncmp(line, "+CME ERROR:", 11) || !strncmp(line, "+CMS ERROR:", 11)) {
        transaction_result = -1;
        at_errors++;
        bool have_error_code=false;
        if (strncmp(line, "ERROR", 5)) {
            char *end;
            long code = strtol(line + 11, &end, 10);
            if (end != line + 11 && *end == 0 && code >= INT_MIN && code <= INT_MAX) {
                last_error_code = (int)code;
                have_error_code=true;
            }
        }
        if (have_error_code) ESP_LOGW("modem", "AT error code=%d", last_error_code);
        else ESP_LOGW("modem", "AT error");
    }
    else if (!strncmp(line, "+CMGL:", 6)) {
        ESP_LOGI("sms","STORE %s",line);
        int index, status;
        if (sscanf(line, "+CMGL: %d,%d", &index, &status)==2 && index>=0 && status>=0 && status<=1 && sms_count<16)
            sms_indices[sms_count++]=index;
    } else if (!strncmp(line,"+CMTI:",6)) ESP_LOGI("sms","NEW %s",line);
    else if (!strncmp(line, "+CMGR:", 6)) waiting_pdu = true;
    else if (waiting_pdu && line_used && strspn(line,"0123456789ABCDEFabcdef")==line_used) {
        if(line_used<sizeof(pdu)) strcpy(pdu,line);
        waiting_pdu=false;
    } else if (!strncmp(line,"+CNUM:",6) || !strncmp(line,"+CGNSINF:",9) || !strncmp(line,"+CPIN:",6) || !strncmp(line,"+CREG:",6) || !strncmp(line,"+CMGS:",6) || !strncmp(line,"+CPMS:",6) || !strncmp(line,"+CSQ:",5)) {
        if(strlen(response)+line_used+2<sizeof(response)) {strcat(response,line);strcat(response,"\n");}
    } else if (!strcmp(line,"SMS Ready") || !strcmp(line,"RDY")) ready_sms=false;
}
static void receive(unsigned milliseconds)
{
    uint8_t bytes[128];
    int n=uart_read_bytes(UART_NUM_1,bytes,sizeof(bytes),pdMS_TO_TICKS(milliseconds));
    for(int i=0;i<n;i++) {
        unsigned char c=bytes[i];
        if(c=='>' && line_used==0) saw_prompt=true;
        if(c=='\r') continue;
        if(c=='\n') {
            if(!line_overflow && line_used) received_line();
            line_used=0;line_overflow=false;
        } else if(line_used<sizeof(line)-1) line[line_used++]=(char)c;
        else line_overflow=true;
    }
}
static bool at_timeout(const char *command,unsigned timeout)
{
    // Do not attribute a late terminal response to the next AT command.
    if (awaiting_terminal) {
        int64_t deadline = esp_timer_get_time() + 3000000;
        while (!transaction_result && esp_timer_get_time() < deadline) receive(50);
        if (!transaction_result) {at_timeouts++;return false;}
        awaiting_terminal = false;
    }
    receive(10);
    transaction_result=0;response[0]=0;pdu[0]=0;waiting_pdu=false;
    uart_write_bytes(UART_NUM_1,command,strlen(command));
    uart_write_bytes(UART_NUM_1,"\r",1);
    int64_t deadline=esp_timer_get_time()+(int64_t)timeout*1000;
    while(esp_timer_get_time()<deadline && !transaction_result) receive(50);
    if(!transaction_result) {
        // Finish a late response before issuing the next command.
        int64_t drain=esp_timer_get_time()+2000000;
        while(esp_timer_get_time()<drain && !transaction_result) receive(50);
        awaiting_terminal = !transaction_result;
        if (awaiting_terminal) at_timeouts++;
        ESP_LOGW("modem","AT transaction timed out");
        return false;
    }
    return transaction_result==1;
}
static bool at(const char *command) {return at_timeout(command,3000);}

static bool sms_send_part(const char *phone,const char *text,bool public_text,unsigned reference_id,unsigned part)
{
    char encoded[365],cmd[32];
    int length=sms_encode_part(phone,text,reference_id,part,encoded,sizeof(encoded));
    if(length<0) {ESP_LOGW("sms","TX encode_failed to=%s",phone);return false;}
    ESP_LOGI("sms","TX submit to=%s bytes=%u text=%s",phone,(unsigned)strlen(text),public_text?text:"<redacted>");
    ESP_LOGI("sms","TX part=%u/%d concat_ref=%u",part+1,sms_part_count(text),reference_id);
    snprintf(cmd,sizeof(cmd),"AT+CMGS=%d\r",length);
    saw_prompt=false;transaction_result=0;response[0]=0;
    uart_write_bytes(UART_NUM_1,cmd,strlen(cmd));
    int64_t deadline=esp_timer_get_time()+5000000;
    while(!saw_prompt && !transaction_result && esp_timer_get_time()<deadline) receive(50);
    if(!saw_prompt) {
        ESP_LOGW("sms","TX prompt_failed to=%s",phone);
        uart_write_bytes(UART_NUM_1,"\x1b",1);
        awaiting_terminal=!transaction_result;
        if(awaiting_terminal) at_timeouts++;
        return false;
    }
    line_used=0;line_overflow=false;transaction_result=0;
    uart_write_bytes(UART_NUM_1,encoded,strlen(encoded));
    uart_write_bytes(UART_NUM_1,"\x1a",1);
    deadline=esp_timer_get_time()+60000000;
    while(!transaction_result && esp_timer_get_time()<deadline) receive(50);
    awaiting_terminal = !transaction_result;
    if(awaiting_terminal) at_timeouts++;
    bool accepted=transaction_result==1 && strstr(response,"+CMGS:");
    int reference=-1;
    const char *confirmation=strstr(response,"+CMGS:");
    if(confirmation) sscanf(confirmation,"+CMGS: %d",&reference);
    if(accepted) ESP_LOGI("sms","TX network_accepted to=%s reference=%d; handset delivery not confirmed",phone,reference);
    else ESP_LOGW("sms","TX unconfirmed to=%s result=%d; no automatic retry",phone,transaction_result);
    return accepted;
}

static bool sms_send(const char *phone,const char *text,bool public_text)
{
    static unsigned reference;
    unsigned id=(++reference+(unsigned)(esp_timer_get_time()/1000))&255;
    int parts=sms_part_count(text);
    if(parts<1) return false;
    for(int part=0;part<parts;part++)
        if(!sms_send_part(phone,text,public_text,id,(unsigned)part)) return false;
    return true;
}

void modem_state(bool *sim,bool *sms,bool *registered)
{
    *sim=ready_sim;*sms=ready_sms;*registered=network;
}

void modem_diagnostics(modem_diagnostics_t *out)
{
    *out=(modem_diagnostics_t){.at_timeouts=at_timeouts,.at_errors=at_errors,
        .last_error_code=last_error_code,.signal_rssi=signal_rssi};
}

void modem_sms_poll(sms_command_fn handler)
{
    static uint64_t next_state_log;
    char cmd[40];
    if(delete_pending>=0) {
        snprintf(cmd,sizeof(cmd),"AT+CMGD=%d",delete_pending);
        if(!at(cmd)) return;
        delete_pending=-1;
    }
    ready_sim=at("AT+CPIN?") && strstr(response,"+CPIN: READY");
    network=false;
    uint64_t state_now=esp_timer_get_time()/1000000;
    bool log_state=state_now>=next_state_log;
    if(log_state) {
        next_state_log=state_now+30;
        ESP_LOGI("modem","SIM ready=%u CPIN=%s",ready_sim,response[0]?response:"unavailable");
    }
    if(!ready_sim) {ready_sms=false;runtime_sim_number("");return;}
    if(log_state) {
        char number[17]="";
        if(at("AT+CNUM")) {
            const char *comma=strchr(response,',');
            int type=0;
            if(comma && sscanf(comma,",\"%16[+0123456789]\",%d",number,&type)==2) {
                if(type==145 && number[0]!='+' && strlen(number)<16) {memmove(number+1,number,strlen(number)+1);number[0]='+';}
            } else number[0]=0;
        }
        runtime_sim_number(number);
    }
    if(at("AT+CREG?")) {
        int mode,stat;
        if(sscanf(response,"+CREG: %d,%d",&mode,&stat)==2) network=stat==1 || stat==5;
    }
    if(log_state) ESP_LOGI("modem","GSM registered=%u CREG=%s",network,response[0]?response:"unavailable");
    if(!ready_sms) {
        ready_sms=at("AT+CMGF=0") && at("AT+CPMS=\"SM\",\"SM\",\"SM\"") && at("AT+CNMI=2,1,0,0,0");
        ESP_LOGI("modem","SMS transport ready=%u",ready_sms);
        if(!ready_sms) return;
    }
    if(log_state) {
        if(at("AT+CPMS?")) ESP_LOGI("sms","MEMORY %s",response[0]?response:"unavailable");
        if(at("AT+CSQ")) {
            int rssi=-1,ber=-1;
            if(sscanf(response,"+CSQ: %d,%d",&rssi,&ber)==2 && rssi>=0 && rssi<=99) signal_rssi=rssi;
            else signal_rssi=-1;
            ESP_LOGI("modem","SIGNAL %s",response[0]?response:"unavailable");
        }
    }
    sms_count=0;
    if(!at_timeout("AT+CMGL=4,1",25000)) return;
    for(unsigned i=0;i<sms_count;i++) {
        snprintf(cmd,sizeof(cmd),"AT+CMGR=%d,1",sms_indices[i]);
        if(!at(cmd)) continue;
        char phone[17],text[161],reply[512];
        bool decoded=sms_decode(pdu,phone,text);
        bool is_command=decoded && sms_known_command(text);
        reply[0]=0;
        if(!is_command && !modem_store_sms(pdu)){ESP_LOGW("sms","Cannot persist incoming SMS; keeping SIM slot");continue;}
        if(is_command) {
            ESP_LOGI("sms","RX index=%d from=%s bytes=%u text=%s",sms_indices[i],phone,
                     (unsigned)strlen(text),sms_public_text(text)?text:"<redacted>");
            handler(phone,text,reply,sizeof(reply));
            if(!reply[0]) ESP_LOGI("sms","RX no_reply index=%d",sms_indices[i]);
        }
        // Do not execute again if deletion fails; retry deleting this slot first.
        delete_pending=sms_indices[i];
        snprintf(cmd,sizeof(cmd),"AT+CMGD=%d",delete_pending);
        bool deleted=at(cmd);
        if(deleted) delete_pending=-1;
        else ESP_LOGW("sms","RX delete_pending index=%d",delete_pending);
        if(decoded && reply[0]) {
            uint64_t now=esp_timer_get_time()/1000000;
            if(now>=budget_until) {budget_until=now+3600;sent=0;}
            int parts=sms_part_count(reply);
            if(parts<1) {strcpy(reply,"ERR RESPONSE_TOO_LONG; use BLE");parts=1;}
            if(sent+(unsigned)parts<=30) {
                sent+=(unsigned)parts;
                if(!sms_send(phone,reply,sms_public_text(text))) ESP_LOGW("modem","SMS send failed or delivery to network unconfirmed");
            } else ESP_LOGW("sms","TX rate_limited to=%s",phone);
        }
        if(!deleted) return;
    }
}

static bool probe_modem(void)
{
    const int rates[]={9600,115200,57600,38400,19200};
    // Only startup probes may abandon stale AT state and try another UART rate.
    for(unsigned i=0;i<sizeof(rates)/sizeof(rates[0]);i++) {
        if(uart_set_baudrate(UART_NUM_1,rates[i])!=ESP_OK) continue;
        for(unsigned attempt=0;attempt<2;attempt++) {
            receive(10);
            line_used=0;line_overflow=false;transaction_result=0;awaiting_terminal=false;
            uart_write_bytes(UART_NUM_1,"AT\r",3);
            int64_t deadline=esp_timer_get_time()+700000;
            while(!transaction_result && esp_timer_get_time()<deadline) receive(50);
            if(transaction_result==1) {
                ESP_LOGI("modem","UART ready baud=%d",rates[i]);
                return true;
            }
            if(!transaction_result) at_timeouts++;
        }
    }
    return false;
}

esp_err_t modem_start(void)
{
    uart_config_t config = {.baud_rate = 9600, .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    esp_err_t err = uart_is_driver_installed(UART_NUM_1) ? ESP_OK : uart_driver_install(UART_NUM_1, 4096, 0, 0, NULL, 0);
    if (err != ESP_OK) return err;
    if ((err = uart_param_config(UART_NUM_1, &config)) != ESP_OK) return err;
    if ((err = uart_set_pin(UART_NUM_1, 27, 26, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE)) != ESP_OK) return err;
    gpio_set_direction(GPIO_NUM_25, GPIO_MODE_OUTPUT);
    // The modem can remain in PPP after an ESP32 reset; AT&D2 makes DTR terminate it.
    gpio_set_level(GPIO_NUM_25, 1);
    vTaskDelay(pdMS_TO_TICKS(1100));
    gpio_set_level(GPIO_NUM_25, 0);
    vTaskDelay(pdMS_TO_TICKS(300));
    if (!probe_modem()) {
        ESP_LOGI("modem","No AT response; applying PWRKEY pulse");
        gpio_set_level(GPIO_NUM_4, 0);
        gpio_set_direction(GPIO_NUM_4, GPIO_MODE_OUTPUT);
        gpio_set_level(GPIO_NUM_4, 1);
        vTaskDelay(pdMS_TO_TICKS(1200));
        gpio_set_level(GPIO_NUM_4, 0);
        vTaskDelay(pdMS_TO_TICKS(6000));
        if (!probe_modem()) return ESP_ERR_TIMEOUT;
    }
    if (!at("ATE0") || !at("AT+CNMP=13")) return ESP_FAIL;
#ifndef TRACKER_LOG_TEST
    if(at("AT+IPR=115200"))uart_set_baudrate(UART_NUM_1,115200);
#endif
    at("AT+CGPIO=0,48,1,1");
    gnss_enabled=at("AT+CGNSPWR=1");
    return ESP_OK;
}

bool modem_power_off(void)
{
    powered_down=false;
    at("AT+CGNSPWR=0");
    gnss_enabled=false;
    at("AT+CGPIO=0,48,1,0");
    at_timeout("AT+CPOWD=1",15000);
    int64_t deadline=esp_timer_get_time()+5000000;
    while(!powered_down && esp_timer_get_time()<deadline)receive(50);
    ready_sim=false;ready_sms=false;network=false;
    return powered_down;
}

bool modem_recover(unsigned stage)
{
    if(stage==1) {
        if(awaiting_terminal) {
            int64_t deadline=esp_timer_get_time()+3000000;
            while(!transaction_result && esp_timer_get_time()<deadline) receive(50);
            if(transaction_result) {
                awaiting_terminal=false;
                transaction_result=0;
            }
        }
        if(!probe_modem() || !at("ATE0") || !at_timeout("AT+CGATT=0",30000)
                || !at_timeout("AT+COPS=0",30000)) return false;
        if(!gnss_enabled) {
            if(!at("AT+CGNSPWR=1")) return false;
            gnss_enabled=true;
        }
        return true;
    }
    if(stage==2) {
        modem_power_off();
        return modem_start()==ESP_OK;
    }
    return false;
}

static bool decimal(const char *text, double *out)
{
    if (!*text) return false;
    char *end;
    *out = strtod(text, &end);
    return !*end && isfinite(*out);
}

bool modem_read_fix(tracker_fix_t *fix)
{
    if (!at("AT+CGNSINF")) return false;
    char *line = strstr(response, "+CGNSINF:");
    if (!line) return false;
    char *fields[22];
    size_t count = gnss_split_fields(line, fields, 22);
    if (count < 7 || strcmp(fields[0], "1") || strcmp(fields[1], "1")) return false;
    size_t length = strlen(fields[2]);
    if (length != 18 || fields[2][14] != '.') return false;
    for (size_t i = 0; i < length; ++i) if (i != 14 && !isdigit((unsigned char)fields[2][i])) return false;
    tracker_fix_t next = {.hdop=-1};
    if (!decimal(fields[3], &next.latitude) || !decimal(fields[4], &next.longitude) ||
        !decimal(fields[6], &next.speed_kmh) || fabs(next.latitude) > 90 || fabs(next.longitude) > 180 || next.speed_kmh < 0) return false;
    if(count>10 && fields[10][0] && (!decimal(fields[10],&next.hdop) || next.hdop<0 || next.hdop>99.9))return false;
    strcpy(next.utc, fields[2]);
    *fix = next;
    return true;
}

#ifndef TRACKER_LOG_TEST
bool modem_data_begin(const tracker_config_t *config)
{
    if(!ready_sim || !network || !config->apn[0])return false;
    int mode=0,status=0;
    if(!at("AT+CREG?") || sscanf(response,"+CREG: %d,%d",&mode,&status)!=2 || (status!=1 && !(status==5 && config->roaming)))return false;
    if(strpbrk(config->apn,"\"\\\r\n"))return false;
    char cmd[128];snprintf(cmd,sizeof(cmd),"AT+CGDCONT=1,\"IP\",\"%s\"",config->apn);
    if(!at(cmd) || !at("AT&D2"))return false;
    if(!at_timeout("AT+CGATT=1",30000))return false;
    ESP_LOGI("cellular","Dialing mobile data");
    return at_timeout("ATD*99***1#",30000);
}
void modem_data_end(void)
{
    gpio_set_level(GPIO_NUM_25,1);vTaskDelay(pdMS_TO_TICKS(1100));gpio_set_level(GPIO_NUM_25,0);
    vTaskDelay(pdMS_TO_TICKS(300));
    line_used=0;line_overflow=false;transaction_result=0;awaiting_terminal=false;
    if(!at("AT")) {
        vTaskDelay(pdMS_TO_TICKS(1100));uart_write_bytes(UART_NUM_1,"+++",3);vTaskDelay(pdMS_TO_TICKS(1100));
        line_used=0;line_overflow=false;transaction_result=0;awaiting_terminal=false;
        at("ATH");
    }
    ESP_LOGI("cellular","Returned to modem commands");
}
#endif

void modem_save_sleep(modem_sleep_state_t *state,unsigned sleep_seconds)
{
    uint64_t wake=esp_timer_get_time()/1000000+sleep_seconds;
    state->budget_until=budget_until>wake?budget_until-wake:0;
    state->sent=sent;state->delete_pending=delete_pending;
}
void modem_resume_sleep(const modem_sleep_state_t *state)
{budget_until=state->budget_until;sent=state->sent;delete_pending=state->delete_pending;}
