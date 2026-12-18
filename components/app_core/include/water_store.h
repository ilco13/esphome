#pragma once
/*
 * Persistence of the water index in its own NVS partition ("nvs_water"),
 * plus a log of manual index corrections.
 */
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

#define WATER_LOG_MAX 16

typedef struct {
    int64_t ts;          /* unix time (0 if the clock was not set) */
    uint64_t old_l;
    uint64_t new_l;
} water_correction_t;

esp_err_t water_store_init(void);
esp_err_t water_store_load(uint64_t *index_l);       /* ESP_ERR_NOT_FOUND on first boot */
esp_err_t water_store_save(uint64_t index_l);
esp_err_t water_store_log_correction(uint64_t old_l, uint64_t new_l);
/* returns the number of entries copied, newest first */
int water_store_get_log(water_correction_t *out, int max);
