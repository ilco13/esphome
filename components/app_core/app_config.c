#include "app_config.h"
#include <string.h>
#include <stddef.h>
#include <stdlib.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "cJSON.h"

static const char *TAG = "config";
#define NS "cfg"
#define MAX_LISTENERS 8

static app_config_t s_cfg;
static SemaphoreHandle_t s_lock;
static app_config_listener_t s_listeners[MAX_LISTENERS];
static int s_nlisteners;

void app_config_defaults(app_config_t *c)
{
    memset(c, 0, sizeof(*c));
    strcpy(c->hostname, "esphome");
    c->dhcp = true;
    strcpy(c->ntp_server, "pool.ntp.org");
    strcpy(c->tz, "CET-1CEST,M3.5.0,M10.5.0/3");
    c->mqtt_enabled = false;
    strcpy(c->mqtt_uri, "mqtt://192.168.1.10:1883");
    strcpy(c->mqtt_base, "esphome");
    strcpy(c->mqtt_client_id, "esphome");
    c->mqtt_interval_s = 10;
    c->tic_inverted = false;
    c->tic_timeout_s = 10;
    c->pulse_active_low = true;
    c->pulse_min_low_ms = 20;
    c->pulse_min_high_ms = 20;
    c->pulse_max_rate_x10 = 30;
    c->liters_per_pulse = 1;
    c->leak_continuous_min = 60;
    c->leak_night_start_h = 1;
    c->leak_night_end_h = 5;
    c->leak_night_max_l = 20;
    c->absence_mode = false;
    c->tamper_enabled = false;
    c->tamper_active_low = true;
    c->sd_export = true;
    c->tic_mode = TIC_MODE_AUTO;
    c->ha_discovery = true;
    strcpy(c->ha_prefix, "homeassistant");
    c->setup_done = false;
    c->temp_enabled = false;
    c->frost_warn_x10 = 30;
    c->frost_alarm_x10 = 10;
    c->led_mode = LED_MODE_ALL;
}

typedef struct {
    uint32_t version;
    uint32_t size;
    app_config_t cfg;
} cfg_blob_t;

static esp_err_t save(const app_config_t *c)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    cfg_blob_t b = {.version = APP_CONFIG_VERSION, .size = sizeof(app_config_t), .cfg = *c};
    err = nvs_set_blob(h, "cfg", &b, sizeof b);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

/* Size of app_config_t in each blob version: newer versions only append fields. */
static size_t version_size(uint32_t v)
{
    switch (v) {
    case 1: return offsetof(app_config_t, tic_mode);
    case 2: return offsetof(app_config_t, temp_enabled);
    case 3: return offsetof(app_config_t, led_mode);
    case APP_CONFIG_VERSION: return sizeof(app_config_t);
    default: return 0;
    }
}

esp_err_t app_config_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    app_config_defaults(&s_cfg);
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        size_t sz = 0;
        cfg_blob_t *b = NULL;
        if (nvs_get_blob(h, "cfg", NULL, &sz) == ESP_OK && sz >= offsetof(cfg_blob_t, cfg) && sz <= 4096 &&
            (b = malloc(sz)) != NULL && nvs_get_blob(h, "cfg", b, &sz) == ESP_OK) {
            size_t keep = version_size(b->version);
            if (keep && b->size >= keep && sz >= offsetof(cfg_blob_t, cfg) + keep) {
                memcpy(&s_cfg, &b->cfg, keep);      /* newer fields keep their defaults */
                uint32_t v = b->version;
                free(b);
                nvs_close(h);
                if (v == APP_CONFIG_VERSION) {
                    ESP_LOGI(TAG, "configuration loaded");
                    return ESP_OK;
                }
                if (v == 1) s_cfg.setup_done = true;            /* existing installation: no wizard */
                ESP_LOGI(TAG, "configuration migrated from version %lu", (unsigned long)v);
                return save(&s_cfg);
            }
        }
        free(b);
        nvs_close(h);
    }
    ESP_LOGW(TAG, "no valid configuration, using defaults");
    return save(&s_cfg);
}

void app_config_get(app_config_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_cfg;
    xSemaphoreGive(s_lock);
}

esp_err_t app_config_set(const app_config_t *cfg)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cfg = *cfg;
    esp_err_t err = save(&s_cfg);
    xSemaphoreGive(s_lock);
    for (int i = 0; i < s_nlisteners; i++) s_listeners[i](cfg);
    return err;
}

void app_config_add_listener(app_config_listener_t cb)
{
    if (s_nlisteners < MAX_LISTENERS) s_listeners[s_nlisteners++] = cb;
}

esp_err_t app_config_factory_reset(void)
{
    const char *spaces[] = {"cfg", "auth"};
    for (int i = 0; i < 2; i++) {
        nvs_handle_t h;
        if (nvs_open(spaces[i], NVS_READWRITE, &h) == ESP_OK) {
            nvs_erase_all(h);
            nvs_commit(h);
            nvs_close(h);
        }
    }
    return ESP_OK;
}

/* ------------------------------------------------------------------ JSON */

#define J_STR(f)  {#f, 's', offsetof(app_config_t, f), sizeof(((app_config_t *)0)->f)}
#define J_BOOL(f) {#f, 'b', offsetof(app_config_t, f), 0}
#define J_U8(f)   {#f, '1', offsetof(app_config_t, f), 0}
#define J_U16(f)  {#f, '2', offsetof(app_config_t, f), 0}

typedef struct { const char *name; char type; size_t off; size_t size; } field_t;

static const field_t FIELDS[] = {
    J_STR(hostname), J_BOOL(dhcp), J_STR(ip), J_STR(netmask), J_STR(gateway), J_STR(dns),
    J_STR(ntp_server), J_STR(tz),
    J_BOOL(mqtt_enabled), J_STR(mqtt_uri), J_STR(mqtt_user), J_STR(mqtt_pass),
    J_STR(mqtt_base), J_STR(mqtt_client_id), J_U16(mqtt_interval_s),
    J_BOOL(tic_inverted), J_U16(tic_timeout_s),
    J_BOOL(pulse_active_low), J_U16(pulse_min_low_ms), J_U16(pulse_min_high_ms),
    J_U16(pulse_max_rate_x10), J_U16(liters_per_pulse),
    J_U16(leak_continuous_min), J_U8(leak_night_start_h), J_U8(leak_night_end_h),
    J_U16(leak_night_max_l), J_BOOL(absence_mode), J_BOOL(tamper_enabled), J_BOOL(tamper_active_low),
    J_BOOL(sd_export),
    J_U8(tic_mode), J_BOOL(ha_discovery), J_STR(ha_prefix), J_BOOL(setup_done),
    J_BOOL(temp_enabled), J_U16(frost_warn_x10), J_U16(frost_alarm_x10),
    J_U8(led_mode),
};

static bool is_secret(const char *name) { return strcmp(name, "mqtt_pass") == 0; }

char *app_config_to_json(const app_config_t *c, bool include_secrets)
{
    cJSON *o = cJSON_CreateObject();
    const uint8_t *base = (const uint8_t *)c;
    for (size_t i = 0; i < sizeof FIELDS / sizeof FIELDS[0]; i++) {
        const field_t *f = &FIELDS[i];
        const void *p = base + f->off;
        if (is_secret(f->name) && !include_secrets) {
            /* tell the UI whether a password is set, never its value */
            cJSON_AddBoolToObject(o, "mqtt_pass_set", ((const char *)p)[0] != 0);
            continue;
        }
        switch (f->type) {
        case 's': cJSON_AddStringToObject(o, f->name, (const char *)p); break;
        case 'b': cJSON_AddBoolToObject(o, f->name, *(const bool *)p); break;
        case '1': cJSON_AddNumberToObject(o, f->name, *(const uint8_t *)p); break;
        case '2': cJSON_AddNumberToObject(o, f->name, *(const uint16_t *)p); break;
        }
    }
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s;
}

esp_err_t app_config_from_json(app_config_t *c, const char *json)
{
    cJSON *o = cJSON_Parse(json);
    if (!o) return ESP_ERR_INVALID_ARG;
    uint8_t *base = (uint8_t *)c;
    esp_err_t err = ESP_OK;
    for (size_t i = 0; i < sizeof FIELDS / sizeof FIELDS[0]; i++) {
        const field_t *f = &FIELDS[i];
        cJSON *it = cJSON_GetObjectItemCaseSensitive(o, f->name);
        if (!it) continue;
        void *p = base + f->off;
        switch (f->type) {
        case 's':
            if (!cJSON_IsString(it) || strlen(it->valuestring) >= f->size) { err = ESP_ERR_INVALID_ARG; break; }
            strcpy((char *)p, it->valuestring);
            break;
        case 'b':
            if (!cJSON_IsBool(it)) { err = ESP_ERR_INVALID_ARG; break; }
            *(bool *)p = cJSON_IsTrue(it);
            break;
        case '1':
            if (!cJSON_IsNumber(it) || it->valuedouble < 0 || it->valuedouble > 255) { err = ESP_ERR_INVALID_ARG; break; }
            *(uint8_t *)p = (uint8_t)it->valuedouble;
            break;
        case '2':
            if (!cJSON_IsNumber(it) || it->valuedouble < 0 || it->valuedouble > 65535) { err = ESP_ERR_INVALID_ARG; break; }
            *(uint16_t *)p = (uint16_t)it->valuedouble;
            break;
        }
        if (err != ESP_OK) break;
    }
    cJSON_Delete(o);
    /* sanity */
    if (err == ESP_OK) {
        if (c->leak_night_start_h > 23 || c->leak_night_end_h > 23) err = ESP_ERR_INVALID_ARG;
        if (c->pulse_min_low_ms < 1 || c->pulse_min_high_ms < 1 || c->liters_per_pulse < 1) err = ESP_ERR_INVALID_ARG;
        if (c->frost_warn_x10 > 200 || c->frost_alarm_x10 > c->frost_warn_x10) err = ESP_ERR_INVALID_ARG;
        if (c->led_mode > LED_MODE_OFF) err = ESP_ERR_INVALID_ARG;
        if (c->mqtt_interval_s < 1 || c->tic_timeout_s < 2) err = ESP_ERR_INVALID_ARG;
    }
    return err;
}
