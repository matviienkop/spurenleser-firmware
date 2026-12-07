#pragma once
#include "tracker.h"
typedef enum {
    UPLOAD_SKIPPED, UPLOAD_SUCCESS, UPLOAD_CONNECT_FAILED,
    UPLOAD_TRANSPORT_FAILED, UPLOAD_HTTP_FAILED, UPLOAD_STORAGE_FAILED
} upload_result_kind_t;
typedef struct {upload_result_kind_t kind;int http_status;unsigned acknowledged;} upload_result_t;
upload_result_t uploader_run(const tracker_config_t *config);
int uploader_last_status(void);
