#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
const char *esp_err_to_name(esp_err_t error);
typedef struct {size_t size;bool encrypted;} esp_partition_t;
#define ESP_PARTITION_TYPE_DATA 1
const esp_partition_t *esp_partition_find_first(int,int,const char *);
esp_err_t esp_partition_read(const esp_partition_t *,size_t,void *,size_t);
esp_err_t esp_partition_write(const esp_partition_t *,size_t,const void *,size_t);
esp_err_t esp_partition_erase_range(const esp_partition_t *,size_t,size_t);
#define ESP_MAC_WIFI_STA 0
esp_err_t esp_read_mac(uint8_t *,int);
typedef struct {int slot;} sdmmc_host_t;
#define SDSPI_HOST_DEFAULT() ((sdmmc_host_t){.slot=1})
#define SDSPI_DEFAULT_DMA 0
typedef struct {int mosi_io_num,miso_io_num,sclk_io_num,quadwp_io_num,quadhd_io_num,max_transfer_sz;} spi_bus_config_t;
esp_err_t spi_bus_initialize(int,const spi_bus_config_t *,int);
esp_err_t spi_bus_free(int);
typedef struct {int gpio_cs,host_id;} sdspi_device_config_t;
#define SDSPI_DEVICE_CONFIG_DEFAULT() ((sdspi_device_config_t){0})
typedef struct {bool format_if_mount_failed;int max_files;} esp_vfs_fat_sdmmc_mount_config_t;
typedef struct {int unused;} sdmmc_card_t;
esp_err_t esp_vfs_fat_sdspi_mount(const char *,const sdmmc_host_t *,const sdspi_device_config_t *,const esp_vfs_fat_sdmmc_mount_config_t *,sdmmc_card_t **);
