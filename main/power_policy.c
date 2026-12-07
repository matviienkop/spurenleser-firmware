#include "power_policy.h"

int battery_percent(int mv)
{
    // Approximate rested single-cell Li-ion curve; not a coulomb counter.
    static const int voltage[]={3300,3500,3600,3680,3740,3800,3850,3910,3980,4070,4200};
    if(mv<2500 || mv>4350)return -1;
    if(mv<=voltage[0])return 0;
    for(unsigned i=1;i<sizeof(voltage)/sizeof(voltage[0]);i++)
        if(mv<voltage[i])return (int)(i-1)*10+(mv-voltage[i-1])*10/(voltage[i]-voltage[i-1]);
    return 100;
}
power_reading_t power_reading(bool measurement_valid,int millivolts)
{
    power_reading_t reading={.measurement_valid=measurement_valid,.millivolts=measurement_valid?millivolts:0,
        .percent=-1,.source=POWER_SOURCE_UNKNOWN};
    if(!measurement_valid)return reading;
    // Q7 disconnects the battery divider when VBUS is present on this board.
    if(millivolts>=0 && millivolts<1000)reading.source=POWER_SOURCE_EXTERNAL;
    else if(millivolts>=2500 && millivolts<=4350) {
        reading.source=POWER_SOURCE_BATTERY;
        reading.percent=battery_percent(millivolts);
    }
    return reading;
}
unsigned power_interval(power_source_t source,int percent)
{
    if(source==POWER_SOURCE_EXTERNAL)return 30;
    return source==POWER_SOURCE_BATTERY?battery_interval(percent):900;
}
bool power_should_sleep(power_source_t source) {return source!=POWER_SOURCE_EXTERNAL;}
power_cycle_action_t power_cycle_action(power_source_t source,bool commissioning,bool grace_active,uint64_t elapsed_us,int percent)
{
    if(!commissioning && !grace_active && power_should_sleep(source))return POWER_CYCLE_SLEEP;
    if(elapsed_us>=(uint64_t)power_interval(source,percent)*1000000)return POWER_CYCLE_MEASURE;
    return POWER_CYCLE_WAIT;
}
unsigned battery_interval(int percent) {return percent>=50 && percent<=100?300:900;}
uint64_t cycle_sleep_us(unsigned interval_seconds,uint64_t elapsed_us)
{
    uint64_t period=(uint64_t)interval_seconds*1000000;
    return elapsed_us<period?period-elapsed_us:1000000;
}

bool power_motion_enabled(power_source_t source,int percent)
{
    return source==POWER_SOURCE_EXTERNAL || (source==POWER_SOURCE_BATTERY && percent>=50 && percent<=100);
}
unsigned power_record_interval(power_source_t source,int percent,bool moving)
{
    return moving && power_motion_enabled(source,percent)?30:power_interval(source,percent);
}
unsigned power_send_interval(power_source_t source,int percent,bool moving)
{
    if(source==POWER_SOURCE_EXTERNAL)return 120;
    return moving && power_motion_enabled(source,percent)?120:power_interval(source,percent);
}
