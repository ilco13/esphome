#include "water_store.h"
#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"

static const char *TAG = "water_store";
#define PART "nvs_water"
#define NS "water"

esp_err_t water_store_init(void)
{
    esp_err_t err = nvs_flash_init_partition(PART);
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "erasing %s (%s)", PART, esp_err_to_name(err));
        nvs_flash_erase_partition(PART);
        err = nvs_flash_init_partition(PART);
    }
    return err;
}

esp_err_t water_store_load(uint64_t *index_l)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open_from_partition(PART, NS, NVS_READONLY, &h);
    if (err != ESP_OK) return ESP_ERR_NOT_FOUND;
    err = nvs_get_u64(h, "idx", index_l);
    nvs_close(h);
    return err == ESP_OK ? ESP_OK : ESP_ERR_NOT_FOUND;
}

esp_err_t water_store_save(uint64_t index_l)
{
    /* NVS writes are atomic: an entry is either fully written or ignored. */
    nvs_handle_t h;
    esp_err_t err = nvs_open_from_partition(PART, NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_u64(h, "idx", index_l);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t water_store_log_correction(uint64_t old_l, uint64_t new_l)
{
    water_correction_t log[WATER_LOG_MAX];
    int n = water_store_get_log(log, WATER_LOG_MAX);
    if (n == WATER_LOG_MAX) n--;
    memmove(&log[1], &log[0], (size_t)n * sizeof log[0]);
    time_t now = time(NULL);
    log[0] = (water_correction_t){.ts = now > 1700000000 ? now : 0, .old_l = old_l, .new_l = new_l};
    n++;
    nvs_handle_t h;
    esp_err_t err = nvs_open_from_partition(PART, NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, "log", log, (size_t)n * sizeof log[0]);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

int water_store_get_log(water_correction_t *out, int max)
{
    nvs_handle_t h;
    if (nvs_open_from_partition(PART, NS, NVS_READONLY, &h) != ESP_OK) return 0;
    water_correction_t log[WATER_LOG_MAX];
    size_t sz = sizeof log;
    int n = 0;
    if (nvs_get_blob(h, "log", log, &sz) == ESP_OK) n = (int)(sz / sizeof log[0]);
    nvs_close(h);
    if (n > max) n = max;
    memcpy(out, log, (size_t)n * sizeof log[0]);
    return n;
}
