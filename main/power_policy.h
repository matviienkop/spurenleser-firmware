#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    POWER_SOURCE_UNKNOWN,
    POWER_SOURCE_BATTERY,
    POWER_SOURCE_EXTERNAL
} power_source_t;

typedef enum {
    POWER_CYCLE_WAIT,
    POWER_CYCLE_MEASURE,
    POWER_CYCLE_SLEEP
} power_cycle_action_t;

typedef struct {
    bool measurement_valid;
    int millivolts;
    int percent;
    power_source_t source;
} power_reading_t;

power_reading_t power_reading(bool measurement_valid,int millivolts);
unsigned power_interval(power_source_t source,int percent);
bool power_should_sleep(power_source_t source);
power_cycle_action_t power_cycle_action(power_source_t source,bool commissioning,bool grace_active,uint64_t elapsed_us,int percent);
int battery_percent(int millivolts);
unsigned battery_interval(int percent);
uint64_t cycle_sleep_us(unsigned interval_seconds, uint64_t elapsed_us);

bool power_motion_enabled(power_source_t source,int percent);
unsigned power_record_interval(power_source_t source,int percent,bool moving);
unsigned power_send_interval(power_source_t source,int percent,bool moving);
