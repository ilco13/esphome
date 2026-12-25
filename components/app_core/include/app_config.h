#pragma once
/*
 * Persistent application settings (NVS namespace "cfg").
 * The whole struct is stored as one blob together with a version number.
 * Readers take a copy with app_config_get(); writers use app_config_set(),
 * which persists and then notifies the listeners (MQTT reconnect, water
 * debounce parameters, ...).
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_CONFIG_VERSION 4

typedef struct {
    /* --- network --- */
    char hostname[32];
    bool dhcp;
    char ip[16], netmask[16], gateway[16], dns[16];
    char ntp_server[64];
    char tz[48];                 /* POSIX TZ string */

    /* --- MQTT --- */
    bool mqtt_enabled;
    char mqtt_uri[128];          /* mqtt://host:1883 or mqtts://... */
    char mqtt_user[64];
    char mqtt_pass[64];
    char mqtt_base[64];          /* base topic */
    char mqtt_client_id[32];
    uint16_t mqtt_interval_s;

    /* --- Linky TIC --- */
    bool tic_inverted;           /* invert UART RX line */
    uint16_t tic_timeout_s;      /* "Linky lost" alarm after this */

    /* --- Water --- */
    bool pulse_active_low;
    uint16_t pulse_min_low_ms;   /* level must be stable this long */
    uint16_t pulse_min_high_ms;
    uint16_t pulse_max_rate_x10; /* max accepted pulses per second x10 (30 = 3.0/s) */
    uint16_t liters_per_pulse;   /* 1 for a 1 L/pulse module */
    uint16_t leak_continuous_min;/* 0 = disabled */
    uint8_t  leak_night_start_h; /* night window [start, end) local time */
    uint8_t  leak_night_end_h;
    uint16_t leak_night_max_l;   /* 0 = disabled */
    bool absence_mode;           /* any pulse => leak alarm */
    bool tamper_enabled;
    bool tamper_active_low;

    /* --- storage --- */
    bool sd_export;

    /* --- version 2 (fields are only ever appended: see migration in app_config.c) --- */
    uint8_t tic_mode;            /* TIC_MODE_AUTO / HISTORIQUE / STANDARD */
    bool ha_discovery;           /* publish Home Assistant MQTT discovery */
    char ha_prefix[32];          /* discovery prefix, "homeassistant" */
    bool setup_done;             /* first-boot wizard completed */

    /* --- version 3 --- */
    bool temp_enabled;           /* DS18B20 on the water pipe */
    uint16_t frost_warn_x10;     /* tenths of a degree C, >= 0 */
    uint16_t frost_alarm_x10;

    /* --- version 4 --- */
    uint8_t led_mode;            /* LED_MODE_ALL / ALERTS / OFF */
} app_config_t;

enum { TIC_MODE_AUTO = 0, TIC_MODE_HISTORIQUE = 1, TIC_MODE_STANDARD = 2 };
enum { LED_MODE_ALL = 0, LED_MODE_ALERTS = 1, LED_MODE_OFF = 2 };

esp_err_t app_config_init(void);           /* loads or creates defaults */
void app_config_get(app_config_t *out);
esp_err_t app_config_set(const app_config_t *cfg);
void app_config_defaults(app_config_t *cfg);
esp_err_t app_config_factory_reset(void);  /* erases the "cfg" and "auth" namespaces */

typedef void (*app_config_listener_t)(const app_config_t *cfg);
void app_config_add_listener(app_config_listener_t cb);

/* JSON helpers (implemented with cJSON). Passwords are never exported. */
char *app_config_to_json(const app_config_t *cfg, bool include_secrets);   /* malloc'd */
esp_err_t app_config_from_json(app_config_t *cfg, const char *json);       /* partial update */

#ifdef __cplusplus
}
#endif
