#pragma once
#include "tracker.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#define SETTINGS_REPORT_MAX_BYTES 1024

esp_err_t settings_report_config_load(tracker_config_t *config);
bool settings_report_config_save(const tracker_config_t *config);
bool settings_report_save_config(const tracker_config_t *config,const char *snapshot);
bool settings_report_boot(const tracker_config_t *config,const char *snapshot);
bool settings_report_poll(void);
