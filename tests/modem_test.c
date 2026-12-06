#include "modem.h"
#include "driver/uart.h"
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
static bool persist_sms=true;static unsigned stored_sms;
bool modem_store_sms(const char *pdu){stored_sms++;return persist_sms && pdu && *pdu;}
static char logs[16384];
static char sim_number[17];
void runtime_sim_number(const char *number) {snprintf(sim_number,sizeof(sim_number),"%s",number);}

void test_log(const char *tag,const char *format,...)
{
    (void)tag;size_t used=strlen(logs);va_list args;va_start(args,format);
    vsnprintf(logs+used,sizeof(logs)-used,format,args);va_end(args);
    strcat(logs,"\n");
}
static char queue[8192],outgoing[512],command[512];
static size_t read_at,write_at,command_at;
static int64_t now;
static bool installed,deleted,submit,fail_send;
static const char *expected="STATUS";
static const char *reply_override;
static const char *gnss_override;
static bool ignore_gnss,fail_delete;
static unsigned baud;
static bool data_mode=true;
static unsigned dtr_hangups,power_pulses;
int gpio_set_level(int pin,int level)
{
    if(pin==25 && level) {data_mode=false;dtr_hangups++;}
    if(pin==4 && level)power_pulses++;
    return 0;
}
esp_err_t uart_set_baudrate(int port,unsigned rate){(void)port;baud=rate;return ESP_OK;}
static unsigned handled,sends,probes;
static const char *pdu="00000B912120550521F30008621220210000000C005300540041005400550053";
int64_t esp_timer_get_time(void){return now;}
void vTaskDelay(uint32_t ticks){now+=(int64_t)ticks*1000;}
static void feed(const char *text)
{
    if(read_at==write_at){read_at=0;write_at=0;}
    assert(write_at+strlen(text)<sizeof(queue));strcpy(queue+write_at,text);write_at+=strlen(text);
}
bool uart_is_driver_installed(int port){(void)port;return installed;}
esp_err_t uart_driver_install(int port,int rx,int tx,int len,void *q,int flags)
{(void)port;(void)rx;(void)tx;(void)len;(void)q;(void)flags;installed=true;return 0;}
esp_err_t uart_param_config(int port,const uart_config_t *config){(void)port;assert(config->baud_rate==9600);return 0;}
esp_err_t uart_set_pin(int port,int tx,int rx,int rts,int cts){(void)port;(void)rts;(void)cts;assert(tx==27&&rx==26);return 0;}
static void execute(void)
{
    if(!strcmp(command,"AT")) {probes++;if(data_mode || baud!=115200) return;}
    if(!strcmp(command,"AT+CPIN?"))feed("\r\n+CPIN: READY\r\nOK\r\n");
    else if(!strcmp(command,"AT+CNUM"))feed("\r\n+CNUM: \"\",\"12025550123\",145\r\nOK\r\n");
    else if(!strcmp(command,"AT+CPOWD=1"))feed("\r\nNORMAL POWER DOWN\r\n");
    else if(!strcmp(command,"AT+CREG?"))feed("\r\n+CREG: 0,1\r\nOK\r\n");
    else if(!strcmp(command,"AT+CSQ"))feed("\r\n+CSQ: 17,0\r\nOK\r\n");
    else if(!strcmp(command,"AT+CGNSINF") && ignore_gnss)return;
    else if(!strcmp(command,"AT+CMGL=4,1")) {
        if(!deleted){feed("\r\n+CMGL: 0,0,,27\r\n");feed(pdu);feed("\r\n+CMTI: \"SM\",1\r\n");}feed("\r\nOK\r\n");
    } else if(!strcmp(command,"AT+CMGR=0,1")) {
        feed("\r\n+CMGR: 0,,27\r\n+CMTI: \"SM\",1\r\n");feed(pdu);feed("\r\nOK\r\n");
    } else if(!strcmp(command,"AT+CMGD=0")){if(fail_delete)feed("\r\nERROR\r\n");else {deleted=true;feed("\r\nOK\r\n");}}
    else if(!strncmp(command,"AT+CMGS=",8)){submit=true;feed("\r\n> ");}
    else if(!strcmp(command,"AT+CGNSINF"))feed(gnss_override?gnss_override:"\r\n+CMTI: \"SM\",1\r\n+CGNSINF: 1,1,20261202120000.000,52.000000,21.000000,90.0,0.0,0.0,,,,,,,,,,,,\r\nOK\r\n");
    else feed("\r\nOK\r\n");
}
int uart_write_bytes(int port,const void *data,size_t size)
{
    (void)port;const char *bytes=data;
    for(size_t i=0;i<size;i++) {
        if(submit && bytes[i]==26){command[command_at]=0;strcpy(outgoing,command);command_at=0;submit=false;sends++;feed(fail_send?"\r\n+CMS ERROR: 500\r\n":"\r\n+CMGS: 42\r\nOK\r\n");}
        else if(!submit && bytes[i]=='\r'){command[command_at]=0;execute();command_at=0;}
        else {assert(command_at<sizeof(command)-1);command[command_at++]=bytes[i];}
    }
    return (int)size;
}
int uart_read_bytes(int port,void *data,uint32_t size,uint32_t timeout)
{
    (void)port;now+=1000;
    size_t n=write_at-read_at;if(n>7)n=7;if(n>size)n=size;
    if(!n)now+=(int64_t)timeout*1000;
    memcpy(data,queue+read_at,n);read_at+=n;return (int)n;
}
static void handle(const char *phone,const char *text,char *reply,unsigned cap)
{
    assert(!strcmp(phone,"+12025550123"));assert(!strcmp(text,expected));handled++;
    snprintf(reply,cap,"%s",reply_override?reply_override:!strcmp(expected,"STATUS")?"OK setup=1":"secret-response");
}
int main(void)
{
    assert(modem_start()==ESP_OK);assert(probes==3);
    assert(!data_mode && dtr_hangups==1 && power_pulses==0);
    tracker_fix_t fix;assert(modem_read_fix(&fix));assert(fix.latitude==52 && fix.longitude==21);
    assert(fix.hdop==-1);
    gnss_override="\r\n+CGNSINF: 1,1,20261202120030.000,52.000100,21.000000,90.0,4.0,0.0,1,,1.2,1.8,1.4,,12,8,,,,,\r\nOK\r\n";
    assert(modem_read_fix(&fix) && fix.hdop==1.2 && fix.speed_kmh==4.0);
    gnss_override="\r\n+CGNSINF: 1,1,20261202120030.000,52.000100,21.000000,90.0,4.0,0.0,1,,nan,1.8,1.4,,12,8,,,,,\r\nOK\r\n";
    assert(!modem_read_fix(&fix));gnss_override=NULL;
    modem_sms_poll(handle);
    assert(!strcmp(sim_number,"+12025550123"));
    bool sim,sms,registered;modem_state(&sim,&sms,&registered);assert(sim&&sms&&registered);
    assert(handled==1 && deleted && sends==1 && strlen(outgoing)>20);
    modem_sms_poll(handle);assert(handled==1 && sends==1);
    assert(strstr(logs,"RX index=0 from=+12025550123 bytes=6 text=STATUS"));
    assert(strstr(logs,"TX submit") && strstr(logs,"text=OK setup=1"));
    assert(strstr(logs,"TX network_accepted") && strstr(logs,"reference=42"));
    deleted=false;expected="AUTH 123456";
    pdu="00000B912120550521F30008621220210000001600410055005400480020003100320033003400350036";
    modem_sms_poll(handle);assert(handled==2 && sends==2);
    assert(strstr(logs,"text=<redacted>"));
    assert(!strstr(logs,"AUTH 123456") && !strstr(logs,"secret-response"));
    deleted=false;expected="STATUS";fail_send=true;
    pdu="00000B912120550521F30008621220210000000C005300540041005400550053";
    modem_sms_poll(handle);assert(handled==3 && sends==3);
    modem_diagnostics_t diagnostics;modem_diagnostics(&diagnostics);
    assert(diagnostics.at_errors==1 && diagnostics.last_error_code==500 && diagnostics.signal_rssi==17);
    assert(strstr(logs,"AT error code=500") && strstr(logs,"TX unconfirmed"));
    char long_reply[201];for(unsigned i=0;i<100;i++) memcpy(long_reply+i*2,"Я",2);long_reply[200]=0;
    reply_override=long_reply;deleted=false;fail_send=false;
    modem_sms_poll(handle);assert(handled==4 && sends==5);
    assert(strstr(logs,"TX part=1/2") && strstr(logs,"TX part=2/2"));
    deleted=false;fail_send=true;
    modem_sms_poll(handle);assert(handled==5 && sends==6);
    pdu="00000B912120550521F30008621220210000000C041F04400438043204350442";
    deleted=false;persist_sms=false;unsigned previous_handled=handled,previous_sends=sends;
    modem_sms_poll(handle);assert(!deleted && stored_sms==1 && handled==previous_handled);
    persist_sms=true;modem_sms_poll(handle);assert(deleted && stored_sms==2 && handled==previous_handled && sends==previous_sends);
    modem_sleep_state_t retained;
    modem_save_sleep(&retained,300);unsigned before=retained.sent;assert(before>0);
    now=0;modem_resume_sleep(&retained);modem_save_sleep(&retained,0);assert(retained.sent==before);
    fail_delete=true;deleted=false;reply_override=NULL;expected="STATUS";
    modem_sms_poll(handle);modem_save_sleep(&retained,0);assert(retained.delete_pending==0);
    fail_delete=false;ignore_gnss=true;
    unsigned timeouts_before=diagnostics.at_timeouts;
    assert(!modem_read_fix(&fix));modem_diagnostics(&diagnostics);assert(diagnostics.at_timeouts>timeouts_before);
    feed("\r\n+CGNSINF: 1,1,20261202120030.000,52.000100,21.000000,90.0,4.0,0.0,,,,,,,,,,,,\r\nOK\r\n");
    assert(modem_recover(1));modem_save_sleep(&retained,0);assert(retained.sent==before && retained.delete_pending==0);
    assert(modem_recover(2));modem_save_sleep(&retained,0);assert(retained.sent==before && retained.delete_pending==0);
    assert(!modem_recover(3));
    fail_delete=false;
    assert(modem_power_off());modem_state(&sim,&sms,&registered);assert(!sim && !sms && !registered);
    puts("PASS: fragmented UART, diagnostics, staged recovery, SMS retention, GNSS");
}
