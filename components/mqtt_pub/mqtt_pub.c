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
#include "esp_crt_bundle.h"
#include "mbedtls/x509_crt.h"
#include "nvs.h"
#include <stdlib.h>
#include "esp_timer.h"
#include "esp_app_desc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

static const char *TAG = "mqtt";
static esp_mqtt_client_handle_t s_client;
static volatile bool s_connected;
static volatile bool s_restart = true;
static volatile uint32_t s_conn_gen;    /* +1 at each connection: the task sees even a short outage */
static volatile bool s_ha_online;       /* Home Assistant (re)started: publish discovery and states again */
static char s_ha_status[64];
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
        s_conn_gen++;
        s_connected = true;
        esp_mqtt_client_publish(s_client, s_lwt_topic, "online", 0, 1, 1);
        if (s_cfg.ha_discovery) esp_mqtt_client_subscribe(s_client, s_ha_status, 1);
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
    case MQTT_EVENT_DATA: {
        esp_mqtt_event_handle_t ev = data;
        size_t n = strlen(s_ha_status);
        if (ev->topic_len == (int)n && !memcmp(ev->topic, s_ha_status, n) &&
            ev->data_len == 6 && !memcmp(ev->data, "online", 6)) {
            ESP_LOGI(TAG, "Home Assistant online");
            s_ha_online = true;
        }
        break;
    }
    default:
        break;
    }
}

/* ------------------------------------------------------------ Home Assistant discovery */

static char s_devid[24];

typedef struct {
    const char *comp;     /* sensor / binary_sensor */
    const char *key;
    const char *name;
    const char *topic;    /* linky / eau */
    const char *tpl;
    const char *unit, *dclass, *sclass, *icon;
} ha_ent_t;

static void ha_publish(const ha_ent_t *e, bool enable)
{
    char t[160];
    snprintf(t, sizeof t, "%s/%s/%s/%s/config", s_cfg.ha_prefix, e->comp, s_devid, e->key);
    if (!enable) {                     /* empty retained payload removes the entity */
        esp_mqtt_client_enqueue(s_client, t, "", 0, 1, 1, true);
        return;
    }
    char buf[96];
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "name", e->name);
    snprintf(buf, sizeof buf, "%s_%s", s_devid, e->key);
    cJSON_AddStringToObject(o, "unique_id", buf);
    snprintf(buf, sizeof buf, "esphome_%s", e->key);
    cJSON_AddStringToObject(o, "object_id", buf);
    snprintf(buf, sizeof buf, "%s/%s", s_cfg.mqtt_base, e->topic);
    cJSON_AddStringToObject(o, "state_topic", buf);
    cJSON_AddStringToObject(o, "value_template", e->tpl);
    cJSON_AddStringToObject(o, "availability_topic", s_lwt_topic);
    if (e->unit) cJSON_AddStringToObject(o, "unit_of_measurement", e->unit);
    if (e->dclass) cJSON_AddStringToObject(o, "device_class", e->dclass);
    if (e->sclass) cJSON_AddStringToObject(o, "state_class", e->sclass);
    if (e->icon) cJSON_AddStringToObject(o, "icon", e->icon);
    cJSON *d = cJSON_AddObjectToObject(o, "device");
    cJSON_AddItemToObject(d, "identifiers", cJSON_CreateStringArray((const char *[]){s_devid}, 1));
    cJSON_AddStringToObject(d, "name", "ESPhome");
    cJSON_AddStringToObject(d, "manufacturer", "DIY");
    cJSON_AddStringToObject(d, "model", "Waveshare " CONFIG_APP_BOARD_NAME " · Linky + eau");
    cJSON_AddStringToObject(d, "sw_version", esp_app_get_description()->version);
    char ip[16];
    net_get_ip(ip, sizeof ip);
    snprintf(buf, sizeof buf, "http://%s/", ip);
    cJSON_AddStringToObject(d, "configuration_url", buf);
    char *js = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (js) {
        esp_mqtt_client_enqueue(s_client, t, js, 0, 1, 1, true);
        cJSON_free(js);
    }
}

/* Entities depend on the contract (index names, HC share, Tempo colour) and on
 * production; they are (re)published on connection and when these change. */
static void ha_discovery(const meter_state_t *st)
{
    bool on = s_cfg.ha_discovery;
    const tic_data_t *t = &st->tic;
    int tariff = st->tic_valid ? meter_tic_tariff(t) : 0;

    static const ha_ent_t FIXED[] = {
        {"sensor", "papp", "Puissance apparente", "linky", "{{ value_json.papp }}", "VA", "apparent_power", "measurement", NULL},
        {"sensor", "linky_total", "Index Linky", "linky", "{{ (value_json.total_wh / 1000) | round(3) }}", "kWh", "energy", "total_increasing", NULL},
        {"sensor", "linky_today", "Électricité aujourd'hui", "linky", "{{ (value_json.today.wh / 1000) | round(3) }}", "kWh", "energy", "total_increasing", NULL},
        {"sensor", "linky_month", "Électricité ce mois", "linky", "{{ (value_json.month.wh / 1000) | round(1) }}", "kWh", "energy", "total_increasing", NULL},
        {"sensor", "iinst", "Intensité", "linky", "{{ value_json.iinst if value_json.iinst is number else value_json.iinst | max }}", "A", "current", "measurement", NULL},
        {"sensor", "periode", "Période tarifaire", "linky", "{{ value_json.periode | default('') }}", NULL, NULL, NULL, "mdi:clock-outline"},
        {"binary_sensor", "linky_ok", "Linky", "linky", "{{ 'ON' if value_json.ok else 'OFF' }}", NULL, "connectivity", NULL, NULL},
        {"sensor", "eau_index", "Index eau", "eau", "{{ value_json.index_m3 }}", "m³", "water", "total_increasing", NULL},
        {"sensor", "eau_debit", "Débit eau", "eau", "{{ value_json.flow_lpm }}", "L/min", "volume_flow_rate", "measurement", NULL},
        {"sensor", "eau_today", "Eau aujourd'hui", "eau", "{{ value_json.today_l }}", "L", "water", "total_increasing", NULL},
        {"sensor", "eau_month", "Eau ce mois", "eau", "{{ value_json.month_l }}", "L", "water", "total_increasing", NULL},
        {"binary_sensor", "fuite", "Fuite d'eau", "eau", "{{ 'ON' if value_json.leak else 'OFF' }}", NULL, "moisture", NULL, NULL},
        {"binary_sensor", "eau_alarme", "Alarme compteur d'eau", "eau", "{{ 'ON' if value_json.tamper else 'OFF' }}", NULL, "tamper", NULL, NULL},
    };
    for (size_t i = 0; i < sizeof FIXED / sizeof FIXED[0]; i++) ha_publish(&FIXED[i], on);
    static const ha_ent_t OLD = {.comp = "binary_sensor", .key = "izar_alarme"};   /* former name of eau_alarme */
    ha_publish(&OLD, false);

    ha_ent_t tmp = {"sensor", "eau_temperature", "Température tuyau d'eau", "eau", "{{ value_json.temp_c }}", "°C", "temperature", "measurement", NULL};
    ha_publish(&tmp, on && s_cfg.temp_enabled);
    ha_ent_t gel = {"binary_sensor", "gel", "Risque de gel", "eau", "{{ 'ON' if value_json.frost else 'OFF' }}", NULL, "cold", NULL, NULL};
    ha_publish(&gel, on && s_cfg.temp_enabled);

    ha_ent_t hc = {"sensor", "hc_pct_today", "Part heures creuses aujourd'hui", "linky",
                   "{{ value_json.today.hc_pct }}", "%", NULL, "measurement", "mdi:percent"};
    ha_publish(&hc, on && tariff >= 2);
    ha_ent_t col = {"sensor", "tempo_couleur", "Couleur Tempo", "linky", "{{ value_json.couleur | default('') }}",
                    NULL, NULL, NULL, "mdi:palette"};
    ha_publish(&col, on && tariff == 4);
    ha_ent_t dem = {"sensor", "tempo_demain", "Couleur Tempo demain", "linky",
                    "{{ {'BLEU':'bleu','BLAN':'blanc','ROUG':'rouge'}.get(value_json.demain, 'inconnue') }}", NULL, NULL, NULL, "mdi:palette-outline"};
    ha_publish(&dem, on && tariff == 4);
    ha_ent_t inj = {"sensor", "injection", "Énergie injectée", "linky", "{{ (value_json.injection_wh / 1000) | round(3) }}",
                    "kWh", "energy", "total_increasing", "mdi:solar-power"};
    ha_publish(&inj, on && t->producer);
    ha_ent_t pinj = {"sensor", "papp_injectee", "Puissance injectée", "linky", "{{ value_json.papp_injectee }}",
                     "VA", "apparent_power", "measurement", "mdi:solar-power"};
    ha_publish(&pinj, on && t->producer);
    ha_ent_t u = {"sensor", "tension", "Tension", "linky",
                  "{{ value_json.tension if value_json.tension is number else value_json.tension[0] }}", "V", "voltage", "measurement", NULL};
    ha_publish(&u, on && t->standard);

    /* one sensor per index (HC, HP, Tempo colours...) for the energy dashboard */
    static const char *const NAMES[TIC_IDX_COUNT] = {
        "Index base", "Index heures creuses", "Index heures pleines", "Index heures normales", "Index pointe mobile",
        "Index HC bleu", "Index HP bleu", "Index HC blanc", "Index HP blanc", "Index HC rouge", "Index HP rouge"};
    for (int i = 0; i < TIC_IDX_COUNT; i++) {
        char key[24], tpl[64];
        snprintf(key, sizeof key, "idx_%s", tic_index_labels[i]);
        for (char *c = key; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
        snprintf(tpl, sizeof tpl, "{{ (value_json.index.%s / 1000) | round(3) }}", tic_index_labels[i]);
        ha_ent_t e = {"sensor", key, NAMES[i], "linky", tpl, "kWh", "energy", "total_increasing", NULL};
        ha_publish(&e, on && (t->index_present & (1u << i)) && tariff != 1);   /* base: = Index Linky */
    }
    ESP_LOGI(TAG, "Home Assistant discovery %s", on ? "published" : "removed");
}

/* ------------------------------------------------------------ mqtts:// */

static char *s_ca;              /* used by the running client: esp-mqtt keeps the pointer */

char *mqtt_pub_ca_get(void)
{
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READONLY, &h) != ESP_OK) return NULL;
    size_t n = 0;
    char *pem = NULL;
    if (nvs_get_str(h, "mqtt_ca", NULL, &n) == ESP_OK && n > 1 && (pem = malloc(n)) != NULL &&
        nvs_get_str(h, "mqtt_ca", pem, &n) != ESP_OK) {
        free(pem);
        pem = NULL;
    }
    nvs_close(h);
    return pem;
}

esp_err_t mqtt_pub_ca_set(const char *pem)
{
    if (strlen(pem) > MQTT_CA_MAX) return ESP_ERR_INVALID_SIZE;
    if (pem[0]) {
        mbedtls_x509_crt crt;
        mbedtls_x509_crt_init(&crt);
        int rc = mbedtls_x509_crt_parse(&crt, (const unsigned char *)pem, strlen(pem) + 1);
        mbedtls_x509_crt_free(&crt);
        if (rc != 0) return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open("cfg", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = pem[0] ? nvs_set_str(h, "mqtt_ca", pem) : nvs_erase_key(h, "mqtt_ca");
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) s_restart = true;
    return err;
}

/* The server is always verified: with the stored authority, else with the public ones. */
static void set_tls(esp_mqtt_client_config_t *mc, const char *uri, const char *ca)
{
    if (strncmp(uri, "mqtts://", 8) != 0 && strncmp(uri, "wss://", 6) != 0) return;
    if (ca) mc->broker.verification.certificate = ca;
    else mc->broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
}

/* ------------------------------------------------------------ broker test */

#define T_OK   BIT0
#define T_FAIL BIT1

typedef struct {
    EventGroupHandle_t eg;
    int rc;               /* CONNACK return code, or -1 for a transport error */
    int sock_errno;
    int cert_flags;       /* why the certificate was refused (MBEDTLS_X509_BADCERT_...) */
    bool tls_failed;
} test_ctx_t;

static void on_test_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    test_ctx_t *c = arg;
    esp_mqtt_event_handle_t ev = data;
    if (id == MQTT_EVENT_CONNECTED) xEventGroupSetBits(c->eg, T_OK);
    else if (id == MQTT_EVENT_ERROR && ev->error_handle) {
        if (ev->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED)
            c->rc = ev->error_handle->connect_return_code;
        else {
            c->sock_errno = ev->error_handle->esp_transport_sock_errno;
            c->cert_flags = ev->error_handle->esp_tls_cert_verify_flags;
            c->tls_failed = ev->error_handle->esp_tls_stack_err != 0;
        }
        xEventGroupSetBits(c->eg, T_FAIL);
    } else if (id == MQTT_EVENT_DISCONNECTED) xEventGroupSetBits(c->eg, T_FAIL);
}

bool mqtt_pub_test(const char *uri, const char *user, const char *pass, char *msg, size_t msz)
{
    app_config_t cfg;
    app_config_get(&cfg);
    if (!pass || !pass[0]) pass = cfg.mqtt_pass;     /* empty: the stored password */
    char cid[48];
    snprintf(cid, sizeof cid, "%s-test", cfg.mqtt_client_id);
    test_ctx_t c = {.eg = xEventGroupCreate(), .rc = 0};
    if (!c.eg) { snprintf(msg, msz, "mémoire insuffisante"); return false; }
    esp_mqtt_client_config_t mc = {
        .broker.address.uri = uri,
        .credentials.client_id = cid,
        .credentials.username = user && user[0] ? user : NULL,
        .credentials.authentication.password = pass && pass[0] ? pass : NULL,
        .network.disable_auto_reconnect = true,
        .network.timeout_ms = 5000,
        .task.priority = 5,
    };
    char *ca = mqtt_pub_ca_get();
    set_tls(&mc, uri, ca);
    esp_mqtt_client_handle_t cl = esp_mqtt_client_init(&mc);
    if (!cl) {
        free(ca);
        vEventGroupDelete(c.eg);
        snprintf(msg, msz, "adresse invalide (attendu mqtt://hôte:port ou mqtts://…)");
        return false;
    }
    esp_mqtt_client_register_event(cl, ESP_EVENT_ANY_ID, on_test_event, &c);
    esp_mqtt_client_start(cl);
    EventBits_t b = xEventGroupWaitBits(c.eg, T_OK | T_FAIL, pdFALSE, pdFALSE, pdMS_TO_TICKS(7000));
    esp_mqtt_client_stop(cl);
    esp_mqtt_client_destroy(cl);
    bool own_ca = ca != NULL;
    free(ca);
    vEventGroupDelete(c.eg);
    if (b & T_OK) { snprintf(msg, msz, "connexion réussie"); return true; }
    static const char *const RC[] = {"", "version du protocole refusée", "identifiant client refusé",
                                     "broker indisponible", "utilisateur ou mot de passe incorrect", "accès non autorisé"};
    if (c.rc > 0 && c.rc <= 5) snprintf(msg, msz, "refusé par le broker : %s", RC[c.rc]);
    else if (c.cert_flags & MBEDTLS_X509_BADCERT_CN_MISMATCH)
        snprintf(msg, msz, "certificat refusé : il n'est pas établi pour cette adresse");
    else if (c.cert_flags || c.tls_failed)
        snprintf(msg, msz, own_ca ? "connexion chiffrée refusée : certificat d'une autre autorité, ou établi pour une autre adresse"
                                  : "connexion chiffrée refusée : certificat privé ? enregistrez son autorité (Avancé)");
    else if (c.sock_errno) snprintf(msg, msz, "broker injoignable (erreur réseau %d)", c.sock_errno);
    else if (b & T_FAIL) snprintf(msg, msz, "connexion fermée par le broker");
    else snprintf(msg, msz, "pas de réponse en 7 s (adresse ou port ?)");
    return false;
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
    snprintf(s_ha_status, sizeof s_ha_status, "%s/status", s_cfg.ha_prefix);
    char mac[18];
    net_get_mac(mac, sizeof mac);
    int k = snprintf(s_devid, sizeof s_devid, "esphome_");
    for (const char *m = mac; *m && k < (int)sizeof s_devid - 1; m++) if (*m != ':') s_devid[k++] = (char)(*m | 0x20);
    s_devid[k] = 0;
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
    free(s_ca);
    s_ca = mqtt_pub_ca_get();
    set_tls(&mc, s_cfg.mqtt_uri, s_ca);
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
    bool prev_tamper = false, prev_lost = false, prev_tlost = false;
    uint8_t prev_frost = 0;
    uint32_t prev_seq = 0;
    bool first = true, was_connected = false;
    uint32_t seen_gen = 0;
    int ha_tariff = -1;
    bool ha_prod = false, ha_std = false;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        if (s_restart && net_is_up()) {
            s_restart = false;
            client_stop();
            client_start();
            first = true;
        }
        if (!s_connected) { was_connected = false; continue; }
        /* new connection (possibly after an outage too short to be seen above) or HA restart:
         * discovery, current alarms and states are published again right away */
        if (s_conn_gen != seen_gen || s_ha_online) {
            if (s_conn_gen != seen_gen) ESP_LOGI(TAG, "(re)connected: publishing everything");
            seen_gen = s_conn_gen;
            s_ha_online = false;
            was_connected = false;
            first = true;
        }

        meter_state_t st;
        meter_state_get(&st);

        int tariff = st.tic_valid ? meter_tic_tariff(&st.tic) : 0;
        if (!was_connected || tariff != ha_tariff || st.tic.producer != ha_prod || st.tic.standard != ha_std) {
            was_connected = true;
            ha_tariff = tariff;
            ha_prod = st.tic.producer;
            ha_std = st.tic.standard;
            ha_discovery(&st);
        }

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
            if (st.frost != prev_frost || (first && st.frost))
                publish_alarm("frost", st.frost != 0, st.frost == 2 ? "alarm" : st.frost == 1 ? "warning" : NULL);
            if (st.temp_lost != prev_tlost || (first && st.temp_lost)) publish_alarm("temp_lost", st.temp_lost, NULL);
            prev_frost = st.frost;
            prev_tlost = st.temp_lost;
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
        publish_json("linky", l, true);
        cJSON_Delete(l);

        cJSON *w = state_json_water(&st, &td, &mo, &yr);
        cJSON_AddBoolToObject(w, "leak", st.leak != 0);
        cJSON_AddBoolToObject(w, "tamper", st.tamper);
        if (st.temp_enabled) {
            cJSON_AddNumberToObject(w, "frost", st.frost);
            cJSON_AddBoolToObject(w, "temp_lost", st.temp_lost);
        }
        cJSON_AddNumberToObject(w, "ts", ts);
        publish_json("eau", w, true);
        cJSON_Delete(w);
    }
}

esp_err_t mqtt_pub_start(void)
{
    app_config_add_listener(on_config);
    return xTaskCreatePinnedToCore(mqtt_task, "mqtt_pub", 6144, NULL, 4, NULL, 0) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
