#pragma once
#include <stdbool.h>
#include "esp_err.h"

typedef enum {
    HTTP_EVENT_ON_CONNECTED,
    HTTP_EVENT_HEADERS_SENT,
    HTTP_EVENT_ON_STATUS_CODE,
    HTTP_EVENT_ON_HEADERS_COMPLETE,
    HTTP_EVENT_ON_DATA,
    HTTP_EVENT_ON_FINISH
} esp_http_client_event_id_t;

typedef struct {
    esp_http_client_event_id_t event_id;
    void *user_data;
    void *data;
    int data_len;
} esp_http_client_event_t;

typedef enum { HTTP_METHOD_GET, HTTP_METHOD_POST } esp_http_client_method_t;

typedef struct {
    const char *url;
    esp_http_client_method_t method;
    int timeout_ms;
    esp_err_t (*crt_bundle_attach)(void *);
    esp_err_t (*event_handler)(esp_http_client_event_t *);
    void *user_data;
    bool disable_auto_redirect;
    int buffer_size;
    int buffer_size_tx;
} esp_http_client_config_t;

typedef struct fake_http_client *esp_http_client_handle_t;

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config);
esp_err_t esp_http_client_set_header(esp_http_client_handle_t client,const char *name,const char *value);
esp_err_t esp_http_client_set_post_field(esp_http_client_handle_t client,const char *body,int length);
esp_err_t esp_http_client_perform(esp_http_client_handle_t client);
int esp_http_client_get_status_code(esp_http_client_handle_t client);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client);
