#pragma once
#include <assert.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERROR_CHECK(x) assert((x)==0)
#define ESP_FAIL -1
#define ESP_ERR_TIMEOUT -2
#define ESP_ERR_NVS_NOT_FOUND 4354
#define ESP_ERR_INVALID_STATE 4353
#define ESP_ERR_INVALID_ARG 258
#define ESP_ERR_NO_MEM 257
