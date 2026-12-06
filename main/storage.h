#pragma once
#include "tracker.h"
#include "esp_err.h"
esp_err_t config_load(tracker_config_t *config);
bool config_save(const tracker_config_t *config);
bool pin_hash(const uint8_t salt[16], const char *pin, uint8_t out[32]);
esp_err_t journal_mount(void);
void journal_close(void);
const char *journal_backend(void);
bool journal_append(const char *source, const char *type, const char *utc, const char *data_json);

bool auth_mac(const uint8_t key[32], const char *text, uint8_t out[32]);

#include "flash_ring.h"
bool journal_flash_after(uint64_t after,ring_position_fn visit,void *context);
