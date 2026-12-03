#pragma once
#include <stdbool.h>
#include "esp_err.h"
typedef struct { char utc[24]; double latitude; double longitude; double speed_kmh; } tracker_fix_t;
typedef void (*sms_command_fn)(const char *phone, const char *command, char *reply, unsigned capacity);
esp_err_t modem_start(void);
bool modem_read_fix(tracker_fix_t *fix);
void modem_sms_poll(sms_command_fn handler);
void modem_state(bool *sim, bool *sms, bool *registered);

bool modem_store_sms(const char *pdu);
