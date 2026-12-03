#pragma once
#include <stdbool.h>
#include "tracker.h"
bool cellular_connect(const tracker_config_t *config);
void cellular_disconnect(void);
bool modem_data_begin(const tracker_config_t *config);
void modem_data_end(void);
