#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "tracker.h"
#include "modem.h"
void runtime_init(void);
tracker_config_t runtime_config(void);
void runtime_sms(const char *phone,const char *command,char *reply,unsigned capacity);
void runtime_ble(uint32_t session,const char *command,char *reply,unsigned capacity);
void runtime_fix(const tracker_fix_t *fix);
void runtime_modem_state(bool sim,bool sms,bool registered);
void runtime_storage(bool sd, bool flash);

void runtime_sim_number(const char *number);

void runtime_server(const char *command,char *reply,unsigned capacity);
