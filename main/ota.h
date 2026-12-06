#pragma once
#include <stdbool.h>
void ota_boot_check(void);
void ota_confirm_running(bool diagnostics_ok);
void ota_check(const char *server,const char *authorization,bool external_power,int battery_percent);
