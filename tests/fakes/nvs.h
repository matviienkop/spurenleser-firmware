#pragma once
#include "esp_err.h"
#include <stddef.h>
typedef int nvs_handle_t;
#define NVS_READONLY 0
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *handle);
esp_err_t nvs_get_blob(nvs_handle_t handle,const char *name,void *out,size_t *size);
esp_err_t nvs_set_blob(nvs_handle_t handle,const char *name,const void *data,size_t size);
esp_err_t nvs_commit(nvs_handle_t handle);
void nvs_close(nvs_handle_t handle);
#include <stdint.h>
#define NVS_READWRITE 1
esp_err_t nvs_get_str(nvs_handle_t handle,const char *name,char *out,size_t *size);
esp_err_t nvs_set_str(nvs_handle_t handle,const char *name,const char *value);
esp_err_t nvs_get_u64(nvs_handle_t handle,const char *name,uint64_t *value);
esp_err_t nvs_set_u64(nvs_handle_t handle,const char *name,uint64_t value);
esp_err_t nvs_commit(nvs_handle_t handle);
