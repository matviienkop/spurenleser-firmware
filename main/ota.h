#pragma once
#include <stdbool.h>
#include "tracker.h"
void ota_boot_check(void);
void ota_confirm_running(bool diagnostics_ok);
// False reports a transport failure eligible for one GSM retry.
bool ota_check(const tracker_config_t *config,const char *authorization,bool external_power,int battery_percent);
