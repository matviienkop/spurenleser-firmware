idf_component_register(SRCS "firmware_identity.c" "ota.c" "ota_signature.c" "retry_policy.c" "settings_report.c" "battery.c" "power_policy.c" "motion_policy.c" "app_main.c" "tracker.c" "storage.c" "journal.c" "flash_ring.c" "modem.c" "sms_pdu.c" "runtime.c" "ble_transport.c" "cellular.c" "uploader.c" "upload_queue.c"
    INCLUDE_DIRS "."
    REQUIRES app_update esp_app_format esp_adc esp_netif esp_event esp_http_client espressif__cjson esp_partition nvs_flash esp_timer esp_driver_uart esp_driver_gpio esp_driver_spi
    esp_driver_sdspi fatfs sdmmc mbedtls esp_hw_support bootloader_support bt)

target_link_libraries(${COMPONENT_TARGET} "-u tracker_firmware_compatibility")
