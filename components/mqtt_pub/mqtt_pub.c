#include "mqtt_pub.h"
#include <string.h>
#include <time.h>
#include "mqtt_client.h"
#include "app_config.h"
#include "meter_state.h"
#include "water_logic.h"
#include "state_json.h"
#include "history.h"
#include "net_eth.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_app_desc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "mqtt";
static esp_mqtt_client_handle_t s_client;
static volatile bool s_connected;
static volatile bool s_restart = true;
static app_config_t s_cfg;
static char s_lwt_topic[96];

bool mqtt_pub_connected(void) { return s_connected; }

static void topic(char *buf, size_t sz, const char *suffix)
{
    snprintf(buf, sz, "%s/%s", s_cfg.mqtt_base, suffix);
}

static void publish_json(const char *suffix, cJSON *o, bool retain)
{
    char t[128];
    topic(t, sizeof t, suffix);
    char *s = cJSON_PrintUnformatted(o);
    if (s) {
        esp_mqtt_client_enqueue(s_client, t, s, 0, 1, retain, true);
        cJSON_free(s);
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED: {
        ESP_LOGI(TAG, "connected");
        s_connected = true;
        esp_mqtt_client_publish(s_client, s_lwt_topic, "online", 0, 1, 1);
        /* device info, retained */
        cJSON *o = cJSON_CreateObject();
        char ip[16], mac[18];
        net_get_ip(ip, sizeof ip);
        net_get_mac(mac, sizeof mac);
        cJSON_AddStringToObject(o, "ip", ip);
        cJSON_AddStringToObject(o, "mac", mac);
        cJSON_AddStringToObject(o, "version", esp_app_get_description()->version);
        cJSON_AddStringToObject(o, "hostname", s_cfg.hostname);
        publish_json("info", o, true);
        cJSON_Delete(o);
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        if (s_connected) ESP_LOGW(TAG, "disconnected");
        s_connected = false;
        break;
    default:
        break;
    }
}

static void client_stop(void)
{
    if (!s_client) return;
    esp_mqtt_client_stop(s_client);
    esp_mqtt_client_destroy(s_client);
    s_client = NULL;
    s_connected = false;
}

static void client_start(void)
{
    app_config_get(&s_cfg);
    if (!s_cfg.mqtt_enabled || !s_cfg.mqtt_uri[0]) return;
    topic(s_lwt_topic, sizeof s_lwt_topic, "status");
    esp_mqtt_client_config_t mc = {
        .broker.address.uri = s_cfg.mqtt_uri,
        .credentials.client_id = s_cfg.mqtt_client_id,
        .credentials.username = s_cfg.mqtt_user[0] ? s_cfg.mqtt_user : NULL,
        .credentials.authentication.password = s_cfg.mqtt_pass[0] ? s_cfg.mqtt_pass : NULL,
        .session.last_will = {.topic = s_lwt_topic, .msg = "offline", .qos = 1, .retain = 1},
        .session.keepalive = 30,
        .network.reconnect_timeout_ms = 5000,
        .task.priority = 5,
        .buffer.size = 2048,
        .outbox.limit = 32 * 1024,
    };
    s_client = esp_mqtt_client_init(&mc);
    if (!s_client) {
        ESP_LOGE(TAG, "invalid MQTT configuration");
        return;
    }
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_mqtt_client_start(s_client);
    ESP_LOGI(TAG, "connecting to %s", s_cfg.mqtt_uri);
}

static void on_config(const app_config_t *c)
{
    (void)c;
    s_restart = true;
}

static void publish_alarm(const char *type, bool active, const char *detail)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "type", type);
    cJSON_AddBoolToObject(o, "active", active);
    if (detail) cJSON_AddStringToObject(o, "detail", detail);
    time_t now = time(NULL);
    cJSON_AddNumberToObject(o, "ts", (double)now);
    publish_json("alarm", o, false);
    cJSON_Delete(o);
}

static void mqtt_task(void *arg)
{
    (void)arg;
    int64_t last_pub = 0;
    uint8_t prev_leak = 0;
    bool prev_tamper = false, prev_lost = false;
    uint32_t prev_seq = 0;
    bool first = true;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        if (s_restart && net_is_up()) {
            s_restart = false;
            client_stop();
            client_start();
            first = true;
        }
        if (!s_connected) continue;

        meter_state_t st;
        meter_state_get(&st);

        if (st.alarm_seq != prev_seq || first) {
            prev_seq = st.alarm_seq;
            if (st.leak != prev_leak || (first && st.leak)) {
                char d[48] = "";
                if (st.leak & LEAK_CONTINUOUS) strcat(d, "continuous ");
                if (st.leak & LEAK_NIGHT) strcat(d, "night ");
                if (st.leak & LEAK_ABSENCE) strcat(d, "absence");
                publish_alarm("leak", st.leak != 0, d);
            }
            if (st.tamper != prev_tamper || (first && st.tamper)) publish_alarm("tamper", st.tamper, NULL);
            if (st.tic_lost != prev_lost || (first && st.tic_lost)) publish_alarm("tic_lost", st.tic_lost, NULL);
            prev_leak = st.leak;
            prev_tamper = st.tamper;
            prev_lost = st.tic_lost;
            last_pub = 0;           /* also refresh states now */
        }

        int64_t now = esp_timer_get_time();
        if (!first && now - last_pub < (int64_t)s_cfg.mqtt_interval_s * 1000000) continue;
        last_pub = now;
        first = false;

        hist_totals_t td, mo, yr;
        history_get_totals(&td, &mo, &yr);
        time_t t = time(NULL);
        double ts = t > 1700000000 ? (double)t : 0;

        cJSON *l = state_json_linky(&st, &td, &mo, &yr);
        cJSON_AddNumberToObject(l, "ts", ts);
        publish_json("linky/state", l, true);
        cJSON_Delete(l);

        cJSON *w = state_json_water(&st, &td, &mo, &yr);
        cJSON_AddBoolToObject(w, "leak", st.leak != 0);
        cJSON_AddBoolToObject(w, "tamper", st.tamper);
        cJSON_AddNumberToObject(w, "ts", ts);
        publish_json("water/state", w, true);
        cJSON_Delete(w);
    }
}

esp_err_t mqtt_pub_start(void)
{
    app_config_add_listener(on_config);
    return xTaskCreatePinnedToCore(mqtt_task, "mqtt_pub", 6144, NULL, 4, NULL, 0) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
