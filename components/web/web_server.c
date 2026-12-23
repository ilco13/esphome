/*
 * HTTP server (core 0): static UI (gzipped, embedded), public JSON API,
 * WebSocket live push, password-protected admin API and OTA upload.
 */
#include "temp_logic.h"
#include "web_server.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <sys/param.h>
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "cJSON.h"
#include "auth.h"
#include "app_config.h"
#include "meter_state.h"
#include "state_json.h"
#include "history.h"
#include "history_sd.h"
#include "sysinfo.h"
#include "metering.h"
#include "water_store.h"
#include "net_eth.h"
#include "mqtt_pub.h"
#include "health.h"
#include "web_guard.h"
#include <errno.h>
#include "lwip/sockets.h"

static const char *TAG = "web";
static httpd_handle_t s_server;

/* ------------------------------------------------------------ slow clients */

/* The server handles one request at a time: one guard per direction is enough. */
static io_guard_t s_rx, s_tx;

static int sock_error(void)
{
    return errno == EAGAIN || errno == EINTR ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
}

static int guarded_recv(httpd_handle_t hd, int fd, char *buf, size_t len, int flags)
{
    (void)hd;
    int64_t t = esp_timer_get_time();
    if (!io_guard_before(&s_rx, fd, t)) return HTTPD_SOCK_ERR_FAIL;
    int n = recv(fd, buf, len, flags);
    int res = n < 0 ? sock_error() : n;
    io_guard_after(&s_rx, t, esp_timer_get_time(), n);
    return res;
}

static int guarded_send(httpd_handle_t hd, int fd, const char *buf, size_t len, int flags)
{
    (void)hd;
    int64_t t = esp_timer_get_time();
    if (!io_guard_before(&s_tx, fd, t)) return HTTPD_SOCK_ERR_FAIL;
    int n = send(fd, buf, len, flags);
    int res = n < 0 ? sock_error() : n;
    io_guard_after(&s_tx, t, esp_timer_get_time(), n);
    return res;
}

/* ------------------------------------------------------------ share per client */

#define MAX_CLIENTS       12
#define MAX_PER_ADDRESS   8       /* a browser: 6 connections + live data of open tabs */
static rate_table_t s_rate;

static bool peer_addr(int fd, uint8_t addr[16])
{
    struct sockaddr_storage ss;
    socklen_t len = sizeof ss;
    memset(addr, 0, 16);
    if (getpeername(fd, (struct sockaddr *)&ss, &len) != 0) return false;
    if (ss.ss_family == AF_INET6) memcpy(addr, &((struct sockaddr_in6 *)&ss)->sin6_addr, 16);
    else memcpy(addr, &((struct sockaddr_in *)&ss)->sin_addr, 4);
    return true;
}

static bool client_take(int fd, int cost)
{
    uint8_t a[16];
    return peer_addr(fd, a) && rate_take(&s_rate, a, cost, esp_timer_get_time());
}

static bool too_many_connections(httpd_handle_t hd, int fd)
{
    uint8_t a[16], b[16];
    int fds[CONFIG_LWIP_MAX_SOCKETS], same = 0;
    size_t n = sizeof fds / sizeof fds[0];
    if (!peer_addr(fd, a) || httpd_get_client_list(hd, &n, fds) != ESP_OK) return false;
    for (size_t i = 0; i < n; i++) same += peer_addr(fds[i], b) && memcmp(a, b, 16) == 0;   /* fd included */
    return same > MAX_PER_ADDRESS;
}

/* Every route goes through here. */
typedef struct {
    const char *uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t *);
    int cost;           /* 0: 1 unit */
    void *ctx;
    bool ws;
} route_t;

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *msg);

static esp_err_t h_dispatch(httpd_req_t *req)
{
    const route_t *r = req->user_ctx;
    if (!client_take(httpd_req_to_sockfd(req), r->cost ? r->cost : 1)) {
        if (!r->ws) {
            httpd_resp_set_hdr(req, "Retry-After", "2");
            send_error(req, "429 Too Many Requests", "trop de requêtes, réessayez dans quelques secondes");
        }
        return ESP_FAIL;        /* closes the connection */
    }
    req->user_ctx = r->ctx;
    return r->handler(req);
}

static esp_err_t on_open(httpd_handle_t hd, int fd)
{
    /* shutdown, not an error: the server then closes the socket itself, once */
    if (too_many_connections(hd, fd) || !client_take(fd, 1)) shutdown(fd, SHUT_RDWR);
    if (s_rx.fd == fd) io_guard_reset(&s_rx, fd);
    if (s_tx.fd == fd) io_guard_reset(&s_tx, fd);
    httpd_sess_set_recv_override(hd, fd, guarded_recv);
    httpd_sess_set_send_override(hd, fd, guarded_send);
    return ESP_OK;
}

/* Logged-in transfers that may last: firmware upload, exports. */
static void allow_long_transfer(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    if (s_rx.fd != fd) io_guard_reset(&s_rx, fd);
    if (s_tx.fd != fd) io_guard_reset(&s_tx, fd);
    s_rx.long_ok = s_tx.long_ok = true;
}

/* ------------------------------------------------------------ static files */

#define ASSET(name, sym, type)                                                  \
    extern const uint8_t sym##_gz_start[] asm("_binary_" #sym "_gz_start");     \
    extern const uint8_t sym##_gz_end[] asm("_binary_" #sym "_gz_end");

ASSET("index.html", index_html, "text/html")
ASSET("admin.html", admin_html, "text/html")
ASSET("app.css", app_css, "text/css")
ASSET("app.js", app_js, "application/javascript")
ASSET("admin.js", admin_js, "application/javascript")
ASSET("manifest.webmanifest", manifest_webmanifest, "application/manifest+json")
ASSET("sw.js", sw_js, "application/javascript")
ASSET("icon.svg", icon_svg, "image/svg+xml")
ASSET("icon-192.png", icon_192_png, "image/png")
ASSET("icon-512.png", icon_512_png, "image/png")
ASSET("icon-maskable.png", icon_maskable_png, "image/png")
ASSET("apple-touch-icon.png", apple_touch_icon_png, "image/png")

typedef struct { const char *uri; const uint8_t *start, *end; const char *type; } asset_t;

static const asset_t ASSETS[] = {
    {"/", index_html_gz_start, index_html_gz_end, "text/html; charset=utf-8"},
    {"/index.html", index_html_gz_start, index_html_gz_end, "text/html; charset=utf-8"},
    {"/admin", admin_html_gz_start, admin_html_gz_end, "text/html; charset=utf-8"},
    {"/admin.html", admin_html_gz_start, admin_html_gz_end, "text/html; charset=utf-8"},
    {"/app.css", app_css_gz_start, app_css_gz_end, "text/css"},
    {"/app.js", app_js_gz_start, app_js_gz_end, "application/javascript"},
    {"/admin.js", admin_js_gz_start, admin_js_gz_end, "application/javascript"},
    {"/manifest.webmanifest", manifest_webmanifest_gz_start, manifest_webmanifest_gz_end, "application/manifest+json"},
    {"/sw.js", sw_js_gz_start, sw_js_gz_end, "application/javascript"},
    {"/icon.svg", icon_svg_gz_start, icon_svg_gz_end, "image/svg+xml"},
    {"/favicon.ico", icon_svg_gz_start, icon_svg_gz_end, "image/svg+xml"},
    {"/icon-192.png", icon_192_png_gz_start, icon_192_png_gz_end, "image/png"},
    {"/icon-512.png", icon_512_png_gz_start, icon_512_png_gz_end, "image/png"},
    {"/icon-maskable.png", icon_maskable_png_gz_start, icon_maskable_png_gz_end, "image/png"},
    {"/apple-touch-icon.png", apple_touch_icon_png_gz_start, apple_touch_icon_png_gz_end, "image/png"},
};

static esp_err_t h_static(httpd_req_t *req)
{
    const asset_t *a = req->user_ctx;
    httpd_resp_set_type(req, a->type);
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)a->start, a->end - a->start);
}

/* ------------------------------------------------------------ helpers */

static esp_err_t send_json(httpd_req_t *req, cJSON *o)
{
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (!s) return httpd_resp_send_500(req);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, s);
    cJSON_free(s);
    return err;
}

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *msg)
{
    httpd_resp_set_status(req, status);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "error", msg);
    return send_json(req, o);
}

static esp_err_t send_ok(httpd_req_t *req)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    return send_json(req, o);
}

/* Reads a JSON body of at most max bytes. Caller deletes. */
static cJSON *read_json_max(httpd_req_t *req, size_t max)
{
    if (req->content_len == 0 || req->content_len > max) return NULL;
    char *buf = malloc(req->content_len + 1);
    if (!buf) return NULL;
    size_t got = 0;
    while (got < req->content_len) {
        int r = httpd_req_recv(req, buf + got, req->content_len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) { free(buf); return NULL; }
        got += (size_t)r;
    }
    buf[got] = 0;
    cJSON *o = cJSON_Parse(buf);
    free(buf);
    return o;
}

static cJSON *read_json(httpd_req_t *req) { return read_json_max(req, 4096); }

/* Admin guard: valid session, and password already changed (except for allowed endpoints). */
static bool guard(httpd_req_t *req, bool allow_must_change)
{
    if (!auth_request_ok(req)) {
        send_error(req, "401 Unauthorized", "login required");
        return false;
    }
    if (auth_must_change() && !allow_must_change) {
        send_error(req, "403 Forbidden", "password change required");
        return false;
    }
    return true;
}

/* ------------------------------------------------------------ public API */

static esp_err_t h_live(httpd_req_t *req)
{
    return send_json(req, state_json_all());
}

static bool query_u32(const char *q, const char *key, uint32_t *out)
{
    char v[16];
    if (httpd_query_key_value(q, key, v, sizeof v) != ESP_OK) return false;
    *out = (uint32_t)strtoul(v, NULL, 10);
    return true;
}

#define HIST_MAX_POINTS 4000

static esp_err_t h_history(httpd_req_t *req)
{
    char q[128] = "", res_s[8] = "hour";
    httpd_req_get_url_query_str(req, q, sizeof q);
    httpd_query_key_value(q, "res", res_s, sizeof res_s);
    hist_res_t res = strcmp(res_s, "min") == 0 ? HIST_MIN : strcmp(res_s, "day") == 0 ? HIST_DAY : HIST_HOUR;
    uint32_t now = (uint32_t)time(NULL);
    uint32_t span = res == HIST_MIN ? 48 * 3600 : res == HIST_HOUR ? 30 * 86400 : 366 * 86400;
    uint32_t from = now - span, to = now + 1;
    query_u32(q, "from", &from);
    query_u32(q, "to", &to);

    /* daily history is returned in full (whole ring, up to ~45 years);
     * minute / hour requests are windows chosen by the UI */
    int max = HIST_MAX_POINTS;
    if (res == HIST_DAY) {
        uint32_t cnt, cap;
        history_ring_info(HIST_DAY, &cnt, &cap);
        (void)cnt;
        max = (int)cap;
    }
    hist_rec_t *recs = heap_caps_malloc((size_t)max * sizeof(hist_rec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!recs) return httpd_resp_send_500(req);
    int n = history_query_all(res, from, to, recs, max);

    /* stream a compact columnar JSON: {"res":"..","t":[..],"wh":[..],"hc":[..],"l":[..],"pa":[..],"pm":[..]} */
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char buf[64];
    snprintf(buf, sizeof buf, "{\"res\":\"%s\",\"n\":%d,\"tariff\":%d", res_s, n, n ? recs[n - 1].tariff : 0);
    httpd_resp_send_chunk(req, buf, HTTPD_RESP_USE_STRLEN);
    static const char *const cols[] = {"t", "wh", "hc", "l", "pa", "pm", "f", "tb", "tw", "tr", "te"};   /* te: tenths of a degree, null = none */
    char *line = malloc(2048);
    esp_err_t err = line ? ESP_OK : ESP_ERR_NO_MEM;     /* client gone: stop at once */
    for (size_t c = 0; c < sizeof cols / sizeof cols[0] && err == ESP_OK; c++) {
        size_t len = (size_t)snprintf(line, 2048, ",\"%s\":[", cols[c]);
        for (int i = 0; i < n && err == ESP_OK; i++) {
            const hist_rec_t *r = &recs[i];
            unsigned long v = 0;
            switch (c) {
            case 0: v = r->ts; break;
            case 1: v = r->wh; break;
            case 2: v = r->wh_offpeak; break;
            case 3: v = r->water_l; break;
            case 4: v = r->papp_avg; break;
            case 5: v = r->papp_max; break;
            case 6: v = r->flags; break;
            case 7: v = r->tempo_daw[0] * 10UL; break;
            case 8: v = r->tempo_daw[1] * 10UL; break;
            case 9: v = r->tempo_daw[2] * 10UL; break;
            }
            int t10;
            if (c < 10) len += (size_t)snprintf(line + len, 2048 - len, i ? ",%lu" : "%lu", v);
            else if (temp_unpack(r->temp_min, &t10)) len += (size_t)snprintf(line + len, 2048 - len, i ? ",%d" : "%d", t10);
            else len += (size_t)snprintf(line + len, 2048 - len, i ? ",null" : "null");
            if (len > 1900) {
                err = httpd_resp_send_chunk(req, line, (ssize_t)len);
                len = 0;
            }
        }
        if (err != ESP_OK) break;
        line[len++] = ']';
        err = httpd_resp_send_chunk(req, line, (ssize_t)len);
    }
    free(line);
    free(recs);
    if (err != ESP_OK) return ESP_FAIL;
    httpd_resp_send_chunk(req, "}", 1);
    return httpd_resp_send_chunk(req, NULL, 0);
}

/* ------------------------------------------------------------ session */

static esp_err_t h_login(httpd_req_t *req)
{
    cJSON *o = read_json(req);
    cJSON *pw = o ? cJSON_GetObjectItem(o, "password") : NULL;
    if (!cJSON_IsString(pw)) {
        cJSON_Delete(o);
        return send_error(req, "400 Bad Request", "password missing");
    }
    char token[65];
    int retry = 0;
    auth_result_t r = auth_login(pw->valuestring, token, &retry);
    cJSON_Delete(o);
    if (r == AUTH_LOCKED) {
        char ra[8];
        snprintf(ra, sizeof ra, "%d", retry);
        httpd_resp_set_hdr(req, "Retry-After", ra);
        return send_error(req, "429 Too Many Requests", "too many attempts, retry later");
    }
    if (r != AUTH_OK) return send_error(req, "401 Unauthorized", "wrong password");
    char cookie[128];
    snprintf(cookie, sizeof cookie, "sid=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=1800", token);
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    cJSON *res = cJSON_CreateObject();
    cJSON_AddBoolToObject(res, "ok", true);
    cJSON_AddBoolToObject(res, "must_change", auth_must_change());
    return send_json(req, res);
}

static esp_err_t h_logout(httpd_req_t *req)
{
    char token[80];
    size_t len = sizeof token;
    if (httpd_req_get_cookie_val(req, "sid", token, &len) == ESP_OK) auth_logout(token);
    httpd_resp_set_hdr(req, "Set-Cookie", "sid=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    return send_ok(req);
}

static esp_err_t h_session(httpd_req_t *req)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "logged_in", auth_request_ok(req));
    cJSON_AddBoolToObject(o, "must_change", auth_must_change());
    return send_json(req, o);
}

/* ------------------------------------------------------------ admin API */

static esp_err_t h_password(httpd_req_t *req)
{
    if (!guard(req, true)) return ESP_OK;
    cJSON *o = read_json(req);
    cJSON *old = o ? cJSON_GetObjectItem(o, "old") : NULL;
    cJSON *nw = o ? cJSON_GetObjectItem(o, "new") : NULL;
    esp_err_t ret;
    char token[80];
    if (!cJSON_IsString(old) || !cJSON_IsString(nw)) ret = send_error(req, "400 Bad Request", "old/new missing");
    else if (!auth_verify_password(old->valuestring)) ret = send_error(req, "403 Forbidden", "current password is wrong");
    else if (strlen(nw->valuestring) < 8 || strlen(nw->valuestring) > 64) ret = send_error(req, "400 Bad Request", "8 to 64 characters");
    else if (auth_set_password(nw->valuestring, auth_request_token(req, token, sizeof token) ? token : NULL) != ESP_OK) ret = send_error(req, "500 Internal Server Error", "save failed");
    else ret = send_ok(req);
    cJSON_Delete(o);
    return ret;
}

static esp_err_t h_config_get(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    app_config_t c;
    app_config_get(&c);
    char *s = app_config_to_json(&c, false);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, s);
    cJSON_free(s);
    return err;
}

static esp_err_t h_config_post(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = read_json(req);
    if (!o) return send_error(req, "400 Bad Request", "invalid JSON");
    /* an empty mqtt_pass means "unchanged" */
    cJSON *pw = cJSON_GetObjectItem(o, "mqtt_pass");
    if (cJSON_IsString(pw) && pw->valuestring[0] == 0) cJSON_DeleteItemFromObject(o, "mqtt_pass");
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    app_config_t c, before;
    app_config_get(&c);
    before = c;
    esp_err_t err = app_config_from_json(&c, s);
    cJSON_free(s);
    if (err != ESP_OK) return send_error(req, "400 Bad Request", "invalid value");
    if (app_config_set(&c) != ESP_OK) return send_error(req, "500 Internal Server Error", "save failed");
    bool reboot = before.dhcp != c.dhcp || strcmp(before.ip, c.ip) || strcmp(before.netmask, c.netmask) ||
                  strcmp(before.gateway, c.gateway) || strcmp(before.dns, c.dns) ||
                  strcmp(before.hostname, c.hostname) || strcmp(before.ntp_server, c.ntp_server) ||
                  strcmp(before.tz, c.tz);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddBoolToObject(r, "ok", true);
    cJSON_AddBoolToObject(r, "reboot_required", reboot);
    return send_json(req, r);
}

static esp_err_t h_water_index(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = read_json(req);
    cJSON *m3 = o ? cJSON_GetObjectItem(o, "m3") : NULL;
    cJSON *l = o ? cJSON_GetObjectItem(o, "liters") : NULL;
    double liters = -1;
    if (cJSON_IsNumber(l)) liters = l->valuedouble;
    else if (cJSON_IsNumber(m3)) liters = m3->valuedouble * 1000.0;
    bool confirmed = cJSON_IsTrue(o ? cJSON_GetObjectItem(o, "confirm") : NULL);
    cJSON_Delete(o);
    o = NULL;
    if (liters < 0 || liters > 1e11) { cJSON_Delete(o); return send_error(req, "400 Bad Request", "invalid index"); }
    /* typo guard: a change of more than 10 m3 must be confirmed explicitly */
    meter_state_t st;
    meter_state_get(&st);
    double delta = liters - (double)st.water_index_l;
    if ((delta > 10000 || delta < -10000) && !confirmed) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "error", "large change, confirmation required");
        cJSON_AddNumberToObject(e, "delta_l", delta);
        cJSON_AddNumberToObject(e, "current_l", (double)st.water_index_l);
        httpd_resp_set_status(req, "409 Conflict");
        return send_json(req, e);
    }
    if (water_meter_set_index((uint64_t)(liters + 0.5)) != ESP_OK)
        return send_error(req, "500 Internal Server Error", "save failed");
    return send_ok(req);
}

static esp_err_t h_water_log(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    water_correction_t log[WATER_LOG_MAX];
    int n = water_store_get_log(log, WATER_LOG_MAX);
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "ts", (double)log[i].ts);
        cJSON_AddNumberToObject(e, "old_l", (double)log[i].old_l);
        cJSON_AddNumberToObject(e, "new_l", (double)log[i].new_l);
        cJSON_AddItemToArray(a, e);
    }
    return send_json(req, a);
}

static esp_err_t h_leak_ack(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    water_meter_ack_leak();
    return send_ok(req);
}

static void reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(1000));
    water_meter_save_now();
    esp_restart();
}

static void schedule_reboot(void)
{
    xTaskCreatePinnedToCore(reboot_task, "reboot", 3072, NULL, 5, NULL, 0);
}

static esp_err_t h_reboot(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    send_ok(req);
    schedule_reboot();
    return ESP_OK;
}

static esp_err_t h_ota(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    allow_long_transfer(req);
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) return send_error(req, "500 Internal Server Error", "no OTA partition");
    if (req->content_len < 1024 || req->content_len > part->size)
        return send_error(req, "400 Bad Request", "taille de fichier invalide");

    char *buf = malloc(4096);
    if (!buf) return send_error(req, "500 Internal Server Error", "no memory");
    size_t left = req->content_len, have = 0;
    while (have < HEALTH_IMAGE_HEAD) {              /* the beginning tells what the image is for */
        int r = httpd_req_recv(req, buf + have, 4096 - have);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) { free(buf); return ESP_FAIL; }
        have += (size_t)r;
        left -= (size_t)r;
    }
    char why[160];
    if (!health_check_image((const uint8_t *)buf, why, sizeof why)) {
        free(buf);
        return send_error(req, "400 Bad Request", why);
    }

    esp_ota_handle_t h;
    /* sequential writes: sectors are erased as they are written, so the
     * metering core is never blocked by one long erase */
    esp_err_t err = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &h);
    if (err != ESP_OK) {
        free(buf);
        if (err == ESP_ERR_OTA_ROLLBACK_INVALID_STATE)
            return send_error(req, "409 Conflict", "la version actuelle est en cours de validation, réessayez dans une minute");
        return send_error(req, "500 Internal Server Error", esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "OTA: %u bytes -> %s", (unsigned)req->content_len, part->label);

    err = esp_ota_write(h, buf, have);
    while (left > 0 && err == ESP_OK) {
        int r = httpd_req_recv(req, buf, MIN(left, 4096));
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) { err = ESP_FAIL; break; }
        err = esp_ota_write(h, buf, (size_t)r);
        if (err != ESP_OK) break;
        left -= (size_t)r;
    }
    free(buf);
    if (err != ESP_OK || left) {
        esp_ota_abort(h);
        return send_error(req, "500 Internal Server Error", "upload failed");
    }
    err = esp_ota_end(h);
    if (err == ESP_OK) err = esp_ota_set_boot_partition(part);
    if (err != ESP_OK) {
        return send_error(req, "400 Bad Request",
                          err == ESP_ERR_OTA_VALIDATE_FAILED ? "fichier incomplet ou abîmé" : esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "OTA done, rebooting");
    send_ok(req);
    schedule_reboot();
    return ESP_OK;
}

static esp_err_t h_diag(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = cJSON_CreateObject();
    const esp_app_desc_t *app = esp_app_get_description();
    cJSON_AddStringToObject(o, "version", app->version);
    cJSON_AddStringToObject(o, "idf", app->idf_ver);
    cJSON_AddStringToObject(o, "build", app->date);
    cJSON_AddStringToObject(o, "partition", esp_ota_get_running_partition()->label);
    cJSON_AddNumberToObject(o, "uptime_s", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddNumberToObject(o, "reset_reason", esp_reset_reason());
    cJSON_AddStringToObject(o, "board", CONFIG_APP_BOARD_NAME);
#if CONFIG_APP_PLAQUE_V2
    cJSON_AddNumberToObject(o, "plaque", 2);
#else
    cJSON_AddNumberToObject(o, "plaque", 1);
#endif
    if (health_rolled_back()) cJSON_AddStringToObject(o, "rolled_back", health_rolled_back());
    const crash_info_t *cr = health_crash();
    if (cr->present) {
        cJSON *c = cJSON_AddObjectToObject(o, "crash");
        cJSON_AddStringToObject(c, "task", cr->task);
        cJSON_AddStringToObject(c, "reason", cr->reason);
        cJSON_AddStringToObject(c, "elf", cr->elf_sha);
        cJSON_AddNumberToObject(c, "pc", cr->pc);
        cJSON_AddNumberToObject(c, "size", cr->size);
    }
    cJSON *pins = cJSON_AddObjectToObject(o, "pins");   /* for the wiring help */
    cJSON_AddNumberToObject(pins, "tic_rx", CONFIG_APP_TIC_RX_GPIO);
    cJSON_AddNumberToObject(pins, "led", CONFIG_APP_LED_GPIO);
    cJSON_AddNumberToObject(pins, "pulse", CONFIG_APP_PULSE_GPIO);
    cJSON_AddNumberToObject(pins, "tamper", CONFIG_APP_TAMPER_GPIO);
    cJSON_AddNumberToObject(pins, "temp", CONFIG_APP_TEMP_GPIO);
    cJSON_AddNumberToObject(o, "heap_internal_free", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(o, "heap_internal_min", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(o, "psram_free", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    char ip[16], mac[18];
    net_get_ip(ip, sizeof ip);
    net_get_mac(mac, sizeof mac);
    cJSON_AddStringToObject(o, "ip", ip);
    cJSON_AddStringToObject(o, "mac", mac);
    cJSON_AddBoolToObject(o, "time_valid", net_time_valid());
    cJSON_AddBoolToObject(o, "mqtt_connected", mqtt_pub_connected());
    cJSON_AddBoolToObject(o, "sd", history_sd_present());

    meter_state_t st;
    meter_state_get(&st);
    cJSON *t = cJSON_AddObjectToObject(o, "tic");
    cJSON_AddNumberToObject(t, "frames_ok", st.tic_stats.frames_ok);
    cJSON_AddNumberToObject(t, "frames_bad", st.tic_stats.frames_bad);
    cJSON_AddNumberToObject(t, "frames_aborted", st.tic_stats.frames_aborted);
    cJSON_AddNumberToObject(t, "groups_ok", st.tic_stats.groups_ok);
    cJSON_AddNumberToObject(t, "groups_bad", st.tic_stats.groups_bad);
    cJSON_AddNumberToObject(t, "index_rejected", st.tic_idx_rejected);
    cJSON *w = cJSON_AddObjectToObject(o, "water");
    cJSON_AddNumberToObject(w, "pulses_boot", st.pulses_boot);
    cJSON_AddNumberToObject(w, "rejected", st.pulses_rejected);
    cJSON_AddNumberToObject(w, "temp_errors", st.temp_errors);

    cJSON *h = cJSON_AddArrayToObject(o, "history");
    static const char *const names[] = {"min", "hour", "day"};
    for (int i = 0; i < HIST_RING_COUNT; i++) {
        uint32_t cnt, cap;
        history_ring_info((hist_res_t)i, &cnt, &cap);
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "ring", names[i]);
        cJSON_AddNumberToObject(e, "count", cnt);
        cJSON_AddNumberToObject(e, "capacity", cap);
        cJSON_AddItemToArray(h, e);
    }

#if CONFIG_FREERTOS_USE_TRACE_FACILITY
    UBaseType_t nt = uxTaskGetNumberOfTasks() + 4;
    TaskStatus_t *ts = malloc(nt * sizeof(TaskStatus_t));
    configRUN_TIME_COUNTER_TYPE total = 0;
    if (ts) {
        nt = uxTaskGetSystemState(ts, nt, &total);
        cJSON *a = cJSON_AddArrayToObject(o, "tasks");
        for (UBaseType_t i = 0; i < nt; i++) {
            cJSON *e = cJSON_CreateObject();
            cJSON_AddStringToObject(e, "name", ts[i].pcTaskName);
            cJSON_AddNumberToObject(e, "prio", ts[i].uxCurrentPriority);
#if CONFIG_FREERTOS_VTASKLIST_INCLUDE_COREID
            cJSON_AddNumberToObject(e, "core", ts[i].xCoreID == tskNO_AFFINITY ? -1 : (int)ts[i].xCoreID);
#endif
            cJSON_AddNumberToObject(e, "stack_free", ts[i].usStackHighWaterMark);
#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
            /* total counts all cores: CPU % of one core = 100 * 2 * runtime / total */
            cJSON_AddNumberToObject(e, "cpu_pct",
                                    total ? (double)((int)(2000.0 * ts[i].ulRunTimeCounter / total)) / 10.0 : 0);
#endif
            cJSON_AddItemToArray(a, e);
        }
        free(ts);
    }
#endif
    return send_json(req, o);
}

static esp_err_t h_system(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    return send_json(req, sysinfo_json());
}

static esp_err_t h_sd_format(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = read_json(req);
    cJSON *c = o ? cJSON_GetObjectItem(o, "confirm") : NULL;
    bool ok = cJSON_IsString(c) && strcmp(c->valuestring, "FORMATER") == 0;
    cJSON_Delete(o);
    if (!ok) return send_error(req, "400 Bad Request", "confirmation missing");
    esp_err_t err = history_sd_format();
    if (err != ESP_OK) return send_error(req, "500 Internal Server Error", esp_err_to_name(err));
    return send_ok(req);
}

static esp_err_t h_sd_remount(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    history_sd_remount();
    return send_ok(req);
}

/* CSV export of a resolution over a time range */
/* ------------------------------------------------------------ aberrant values */

static esp_err_t h_anomalies(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    char q[32] = "", v[4];
    httpd_req_get_url_query_str(req, q, sizeof q);
    if (httpd_query_key_value(q, "rescan", v, sizeof v) == ESP_OK) history_anomalies_scan();

    cJSON *o = cJSON_CreateObject();
    static const char *RES[] = {"min", "hour", "day"};
    static const char *KIND[] = {"", "elec", "water"};
    hist_anomaly_t *an = malloc(48 * sizeof *an);
    hist_fix_t *fx = malloc(HFIX_MAX * sizeof *fx);
    hist_linky_event_t ev[HFIX_EVT_MAX];
    if (!an || !fx) { free(an); free(fx); cJSON_Delete(o); return send_error(req, "500 Internal Server Error", "no memory"); }
    int n = history_anomalies(an, 48);
    cJSON *a = cJSON_AddArrayToObject(o, "anomalies");
    for (int i = 0; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "t0", an[i].t0);
        cJSON_AddNumberToObject(e, "t1", an[i].t1);
        cJSON_AddStringToObject(e, "kind", KIND[an[i].kind]);
        cJSON_AddStringToObject(e, "res", RES[an[i].res]);
        cJSON_AddNumberToObject(e, "value", an[i].value);
        cJSON_AddNumberToObject(e, "proposed", an[i].proposed);
        cJSON_AddNumberToObject(e, "limit", an[i].limit);
        cJSON_AddItemToArray(a, e);
    }
    n = history_fixes(fx, HFIX_MAX);
    a = cJSON_AddArrayToObject(o, "fixes");
    for (int i = 0; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "t0", fx[i].t0);
        cJSON_AddNumberToObject(e, "t1", fx[i].t1);
        cJSON_AddStringToObject(e, "kind", KIND[fx[i].kind]);
        cJSON_AddStringToObject(e, "res", RES[fx[i].res < 3 ? fx[i].res : 0]);
        cJSON_AddBoolToObject(e, "ignored", fx[i].ignored);
        cJSON_AddNumberToObject(e, "amount", fx[i].amount);
        cJSON_AddItemToArray(a, e);
    }
    n = history_linky_events(ev, HFIX_EVT_MAX);
    a = cJSON_AddArrayToObject(o, "linky_events");
    for (int i = 0; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "ts", ev[i].ts);
        cJSON_AddNumberToObject(e, "from_wh", (double)ev[i].from_wh);
        cJSON_AddNumberToObject(e, "to_wh", (double)ev[i].to_wh);
        cJSON_AddItemToArray(a, e);
    }
    meter_state_t st;
    meter_state_get(&st);
    cJSON_AddNumberToObject(o, "tic_index_rejected", st.tic_idx_rejected);
    free(an);
    free(fx);
    return send_json(req, o);
}

static uint8_t kind_of(const cJSON *o)
{
    const cJSON *k = cJSON_GetObjectItem(o, "kind");
    if (!cJSON_IsString(k)) return 0;
    return strcmp(k->valuestring, "elec") == 0 ? HFIX_ELEC : strcmp(k->valuestring, "water") == 0 ? HFIX_WATER : 0;
}

static double num_of(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItem(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : -1;
}

/* body {t0, t1, kind, res, amount} to correct, or {t0, t1, kind, res, ignore:true} */
static esp_err_t h_anomaly_fix(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = read_json(req);
    if (!o) return send_error(req, "400 Bad Request", "invalid JSON");
    double t0 = num_of(o, "t0"), t1 = num_of(o, "t1"), amount = num_of(o, "amount");
    const char *res_s = cJSON_GetStringValue(cJSON_GetObjectItem(o, "res"));
    uint8_t res = res_s && !strcmp(res_s, "hour") ? HIST_HOUR : res_s && !strcmp(res_s, "day") ? HIST_DAY : HIST_MIN;
    bool ignore = cJSON_IsTrue(cJSON_GetObjectItem(o, "ignore"));
    uint8_t kind = kind_of(o);
    cJSON_Delete(o);
    if (t0 < 0 || t1 <= t0 || !kind || (!ignore && (amount <= 0 || amount > 4e9)))
        return send_error(req, "400 Bad Request", "invalid correction");
    esp_err_t e = history_fix_add((uint32_t)t0, (uint32_t)t1, kind, res, ignore ? 0 : (uint32_t)amount, ignore);
    if (e == ESP_ERR_NO_MEM) return send_error(req, "507 Insufficient Storage", "too many corrections");
    return e == ESP_OK ? send_ok(req) : send_error(req, "400 Bad Request", esp_err_to_name(e));
}

static esp_err_t h_anomaly_undo(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = read_json(req);
    if (!o) return send_error(req, "400 Bad Request", "invalid JSON");
    double t0 = num_of(o, "t0");
    uint8_t kind = kind_of(o);
    cJSON_Delete(o);
    if (t0 < 0 || !kind) return send_error(req, "400 Bad Request", "invalid");
    return history_fix_remove((uint32_t)t0, kind) == ESP_OK ? send_ok(req) : send_error(req, "404 Not Found", "no such correction");
}

static esp_err_t h_linky_events_clear(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    history_linky_events_clear();
    return send_ok(req);
}

/* ------------------------------------------------------------ MQTT test, backup / restore */

static esp_err_t h_mqtt_test(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = read_json(req);
    const char *uri = o ? cJSON_GetStringValue(cJSON_GetObjectItem(o, "uri")) : NULL;
    if (!uri || !uri[0]) { cJSON_Delete(o); return send_error(req, "400 Bad Request", "uri missing"); }
    char msg[160];
    bool ok = mqtt_pub_test(uri, cJSON_GetStringValue(cJSON_GetObjectItem(o, "user")),
                            cJSON_GetStringValue(cJSON_GetObjectItem(o, "pass")), msg, sizeof msg);
    cJSON_Delete(o);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddBoolToObject(r, "ok", ok);
    cJSON_AddStringToObject(r, "message", msg);
    return send_json(req, r);
}

static esp_err_t h_mqtt_ca_get(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    char *pem = mqtt_pub_ca_get();
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "pem", pem ? pem : "");
    free(pem);
    return send_json(req, o);
}

static esp_err_t h_mqtt_ca_post(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = read_json_max(req, 8192);
    const char *pem = o ? cJSON_GetStringValue(cJSON_GetObjectItem(o, "pem")) : NULL;
    esp_err_t err = pem ? mqtt_pub_ca_set(pem) : ESP_ERR_INVALID_ARG;
    cJSON_Delete(o);
    if (err == ESP_OK) return send_ok(req);
    return send_error(req, "400 Bad Request", err == ESP_ERR_INVALID_SIZE ? "certificat trop long (3900 caractères au plus)"
                      : err == ESP_ERR_INVALID_ARG ? "certificat illisible (format PEM attendu)" : "enregistrement impossible");
}

/* Full crash report (ELF core), to decode with: idf.py coredump-info -c <file> and the matching ELF.
 * It contains the memory of the tasks: admin only. */
static esp_err_t h_crash_get(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    allow_long_transfer(req);
    const crash_info_t *c = health_crash();
    char *buf = c->present ? malloc(2048) : NULL;
    if (!buf) return send_error(req, "404 Not Found", "aucun rapport");
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"esphome_plantage.bin\"");
    esp_err_t err = ESP_OK;
    for (size_t off = 0; off < c->size && err == ESP_OK; off += 2048) {
        size_t n = MIN(c->size - off, 2048);
        err = health_crash_read(off, buf, n);
        if (err == ESP_OK) err = httpd_resp_send_chunk(req, buf, (ssize_t)n);
    }
    free(buf);
    return err == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : ESP_FAIL;
}

static esp_err_t h_crash_clear(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    return health_crash_clear() == ESP_OK ? send_ok(req) : send_error(req, "500 Internal Server Error", "effacement impossible");
}

static const char *const KIND_NAME[] = {"", "elec", "water"};
static const char *const RES_NAME[] = {"min", "hour", "day"};

/* Settings (without secrets), corrections of aberrant values and, for
 * information, the water index and its correction log. */
static esp_err_t h_backup(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "format", "esphome-backup");
    cJSON_AddNumberToObject(o, "version", 1);
    cJSON_AddNumberToObject(o, "created", (double)time(NULL));
    cJSON_AddStringToObject(o, "firmware", esp_app_get_description()->version);
    app_config_t c;
    app_config_get(&c);
    char *js = app_config_to_json(&c, false);
    cJSON *cfg = js ? cJSON_Parse(js) : NULL;
    free(js);
    if (cfg) {
        cJSON_DeleteItemFromObject(cfg, "mqtt_pass_set");
        cJSON_DeleteItemFromObject(cfg, "setup_done");
        cJSON_AddItemToObject(o, "config", cfg);
    }
    hist_fix_t *fx = malloc(HFIX_MAX * sizeof *fx);
    cJSON *a = cJSON_AddArrayToObject(o, "corrections");
    int n = fx ? history_fixes(fx, HFIX_MAX) : 0;
    for (int i = 0; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "t0", fx[i].t0);
        cJSON_AddNumberToObject(e, "t1", fx[i].t1);
        cJSON_AddStringToObject(e, "kind", KIND_NAME[fx[i].kind]);
        cJSON_AddStringToObject(e, "res", RES_NAME[fx[i].res < 3 ? fx[i].res : 0]);
        cJSON_AddBoolToObject(e, "ignored", fx[i].ignored);
        cJSON_AddNumberToObject(e, "amount", fx[i].amount);
        cJSON_AddItemToArray(a, e);
    }
    free(fx);
    meter_state_t st;
    meter_state_get(&st);
    cJSON *w = cJSON_AddObjectToObject(o, "eau");
    cJSON_AddNumberToObject(w, "index_l", (double)st.water_index_l);
    water_correction_t log[WATER_LOG_MAX];
    n = water_store_get_log(log, WATER_LOG_MAX);
    a = cJSON_AddArrayToObject(w, "corrections_index");
    for (int i = 0; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "ts", (double)log[i].ts);
        cJSON_AddNumberToObject(e, "old_l", (double)log[i].old_l);
        cJSON_AddNumberToObject(e, "new_l", (double)log[i].new_l);
        cJSON_AddItemToArray(a, e);
    }
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char disp[80], d[16];
    strftime(d, sizeof d, "%Y-%m-%d", &tm);
    snprintf(disp, sizeof disp, "attachment; filename=\"esphome_sauvegarde_%s.json\"", d);
    httpd_resp_set_hdr(req, "Content-Disposition", disp);
    char *body = cJSON_Print(o);
    cJSON_Delete(o);
    if (!body) return send_error(req, "500 Internal Server Error", "no memory");
    httpd_resp_set_type(req, "application/json");
    esp_err_t e = httpd_resp_sendstr(req, body);
    cJSON_free(body);
    return e;
}

/* body: a backup file. Restores the settings and the corrections; the water
 * index itself is not touched (it keeps counting). */
static esp_err_t h_restore(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    cJSON *o = read_json_max(req, 32 * 1024);
    if (!o) return send_error(req, "400 Bad Request", "invalid JSON");
    const char *fmt = cJSON_GetStringValue(cJSON_GetObjectItem(o, "format"));
    if (!fmt || strcmp(fmt, "esphome-backup") != 0) { cJSON_Delete(o); return send_error(req, "400 Bad Request", "not an ESPhome backup"); }
    bool reboot = false;
    cJSON *cfg = cJSON_GetObjectItem(o, "config");
    if (cJSON_IsObject(cfg)) {
        cJSON_DeleteItemFromObject(cfg, "mqtt_pass");        /* never in a backup: keep the current one */
        cJSON_DeleteItemFromObject(cfg, "setup_done");
        char *js = cJSON_PrintUnformatted(cfg);
        app_config_t c, before;
        app_config_get(&c);
        before = c;
        esp_err_t err = js ? app_config_from_json(&c, js) : ESP_ERR_NO_MEM;
        cJSON_free(js);
        if (err != ESP_OK) { cJSON_Delete(o); return send_error(req, "400 Bad Request", "invalid settings in backup"); }
        app_config_set(&c);
        reboot = before.dhcp != c.dhcp || strcmp(before.ip, c.ip) || strcmp(before.netmask, c.netmask) ||
                 strcmp(before.gateway, c.gateway) || strcmp(before.dns, c.dns) || strcmp(before.hostname, c.hostname) ||
                 strcmp(before.ntp_server, c.ntp_server) || strcmp(before.tz, c.tz);
    }
    int restored = 0;
    cJSON *e;
    cJSON_ArrayForEach(e, cJSON_GetObjectItem(o, "corrections")) {
        double t0 = num_of(e, "t0"), t1 = num_of(e, "t1"), amount = num_of(e, "amount");
        uint8_t kind = kind_of(e);
        const char *rs = cJSON_GetStringValue(cJSON_GetObjectItem(e, "res"));
        uint8_t res = rs && !strcmp(rs, "hour") ? HIST_HOUR : rs && !strcmp(rs, "day") ? HIST_DAY : HIST_MIN;
        bool ign = cJSON_IsTrue(cJSON_GetObjectItem(e, "ignored"));
        if (t0 < 0 || t1 <= t0 || !kind || (!ign && amount <= 0)) continue;
        if (history_fix_add((uint32_t)t0, (uint32_t)t1, kind, res, ign ? 0 : (uint32_t)amount, ign) == ESP_OK) restored++;
    }
    cJSON_Delete(o);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddBoolToObject(r, "ok", true);
    cJSON_AddBoolToObject(r, "reboot_required", reboot);
    cJSON_AddNumberToObject(r, "corrections", restored);
    return send_json(req, r);
}

static esp_err_t h_export(httpd_req_t *req)
{
    if (!guard(req, false)) return ESP_OK;
    allow_long_transfer(req);
    char q[96] = "", res_s[8] = "hour";
    httpd_req_get_url_query_str(req, q, sizeof q);
    httpd_query_key_value(q, "res", res_s, sizeof res_s);
    hist_res_t res = strcmp(res_s, "min") == 0 ? HIST_MIN : strcmp(res_s, "day") == 0 ? HIST_DAY : HIST_HOUR;
    uint32_t from = 0, to = UINT32_MAX;
    query_u32(q, "from", &from);
    query_u32(q, "to", &to);

    /* the whole range fits in PSRAM (largest ring: 131072 x 64 B = 8 MB) */
    uint32_t cnt, cap;
    history_ring_info(res, &cnt, &cap);
    (void)cnt;
    hist_rec_t *recs = heap_caps_malloc((size_t)cap * sizeof(hist_rec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!recs) return send_error(req, "503 Service Unavailable", "not enough memory");
    int n = history_query_all(res, from, to, recs, (int)cap);
    httpd_resp_set_type(req, "text/csv");
    char disp[96], d0[12] = "debut", d1[12] = "fin";
    struct tm tm0;
    time_t tt;
    if (n > 0) {
        tt = recs[0].ts; localtime_r(&tt, &tm0); strftime(d0, sizeof d0, "%Y-%m-%d", &tm0);
        tt = recs[n - 1].ts; localtime_r(&tt, &tm0); strftime(d1, sizeof d1, "%Y-%m-%d", &tm0);
    }
    static const char *const RN[] = {"minutes", "heures", "jours"};
    snprintf(disp, sizeof disp, "attachment; filename=\"esphome_%s_%s_%s.csv\"", RN[res], d0, d1);
    httpd_resp_set_hdr(req, "Content-Disposition", disp);
    httpd_resp_sendstr_chunk(req, "date;wh;wh_hc;eau_l;papp_moy_va;papp_max_va;iinst_max_a;index_linky_wh;index_eau_l;"
                                 "tempo_bleu_wh;tempo_blanc_wh;tempo_rouge_wh;temp_min_c\n");
    char *out = malloc(4096);
    size_t len = 0;
    for (int i = 0; i < n && out; i++) {
        time_t t = recs[i].ts;
        struct tm tm;
        localtime_r(&t, &tm);
        char d[24];
        strftime(d, sizeof d, res == HIST_DAY ? "%Y-%m-%d" : "%Y-%m-%d %H:%M", &tm);
        int t10;
        char te[12] = "";
        if (temp_unpack(recs[i].temp_min, &t10)) snprintf(te, sizeof te, "%.1f", t10 / 10.0);
        len += (size_t)snprintf(out + len, 4096 - len, "%s;%lu;%lu;%lu;%u;%u;%u;%llu;%llu;%lu;%lu;%lu;%s\n", d,
                                (unsigned long)recs[i].wh, (unsigned long)recs[i].wh_offpeak,
                                (unsigned long)recs[i].water_l, recs[i].papp_avg, recs[i].papp_max,
                                recs[i].iinst_max, (unsigned long long)recs[i].linky_total_wh,
                                (unsigned long long)recs[i].water_index_l, recs[i].tempo_daw[0] * 10UL,
                                recs[i].tempo_daw[1] * 10UL, recs[i].tempo_daw[2] * 10UL, te);
        if (len > 3900 || i == n - 1) {
            if (httpd_resp_send_chunk(req, out, (ssize_t)len) != ESP_OK) break;
            len = 0;
        }
    }
    free(out);
    free(recs);
    return httpd_resp_sendstr_chunk(req, NULL);
}

/* ------------------------------------------------------------ WebSocket */

/* Browsers let any web page open a WebSocket to a local address: accept our own pages only. */
static esp_err_t ws_check_origin(httpd_req_t *req)
{
    char origin[128], host[112];
    if (!client_take(httpd_req_to_sockfd(req), 1)) return ESP_FAIL;
    if (httpd_req_get_hdr_value_len(req, "Origin") == 0) return ESP_OK;     /* not a browser */
    if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof origin) == ESP_OK &&
        httpd_req_get_hdr_value_str(req, "Host", host, sizeof host) == ESP_OK &&
        web_same_origin(origin, host)) return ESP_OK;
    ESP_LOGW(TAG, "WebSocket refused: page from another site");
    send_error(req, "403 Forbidden", "origin");
    return ESP_FAIL;
}

static esp_err_t h_ws(httpd_req_t *req)
{
    if (req->method == HTTP_GET) return ESP_OK;     /* handshake */
    /* clients do not send anything useful: read and drop */
    httpd_ws_frame_t f = {0};
    esp_err_t err = httpd_ws_recv_frame(req, &f, 0);
    if (err != ESP_OK || f.len == 0 || f.len > 256) return err;
    uint8_t buf[257];
    f.payload = buf;
    return httpd_ws_recv_frame(req, &f, f.len);
}

typedef struct { char *json; size_t len; } ws_job_t;

static void ws_send_all(void *arg)
{
    ws_job_t *job = arg;
    int fds[CONFIG_LWIP_MAX_SOCKETS];
    size_t n = sizeof fds / sizeof fds[0];
    if (httpd_get_client_list(s_server, &n, fds) == ESP_OK) {
        httpd_ws_frame_t f = {.type = HTTPD_WS_TYPE_TEXT, .payload = (uint8_t *)job->json, .len = job->len};
        for (size_t i = 0; i < n; i++) {
            if (httpd_ws_get_fd_info(s_server, fds[i]) == HTTPD_WS_CLIENT_WEBSOCKET) {
                /* phone asleep, network gone: drop it instead of waiting for it every second */
                if (httpd_ws_send_frame_async(s_server, fds[i], &f) != ESP_OK) httpd_sess_trigger_close(s_server, fds[i]);
            }
        }
    }
    cJSON_free(job->json);
    free(job);
}

static bool ws_has_clients(void)
{
    int fds[CONFIG_LWIP_MAX_SOCKETS];
    size_t n = sizeof fds / sizeof fds[0];
    if (httpd_get_client_list(s_server, &n, fds) != ESP_OK) return false;
    for (size_t i = 0; i < n; i++) {
        if (httpd_ws_get_fd_info(s_server, fds[i]) == HTTPD_WS_CLIENT_WEBSOCKET) return true;
    }
    return false;
}

static void ws_push_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (!s_server || !ws_has_clients()) continue;
        ws_job_t *job = malloc(sizeof *job);
        if (!job) continue;
        cJSON *o = state_json_all();
        job->json = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        if (!job->json) { free(job); continue; }
        job->len = strlen(job->json);
        if (httpd_queue_work(s_server, ws_send_all, job) != ESP_OK) {
            cJSON_free(job->json);
            free(job);
        }
    }
}

/* ------------------------------------------------------------ start */

static void add_route(const route_t *r)
{
    httpd_uri_t u = {.uri = r->uri, .method = r->method, .handler = h_dispatch, .user_ctx = (void *)r,
                     .is_websocket = r->ws, .ws_pre_handshake_cb = r->ws ? ws_check_origin : NULL};
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &u));
}

esp_err_t web_server_start(void)
{
    ESP_ERROR_CHECK(auth_init());
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.core_id = 0;
    cfg.task_priority = 5;
    cfg.stack_size = 8192;
    cfg.max_uri_handlers = 56;
    cfg.max_open_sockets = MAX_CLIENTS;
    cfg.lru_purge_enable = true;
    cfg.recv_wait_timeout = 5;
    cfg.send_wait_timeout = 5;
    cfg.open_fn = on_open;
    esp_err_t err = httpd_start(&s_server, &cfg);
    if (err != ESP_OK) return err;

    for (size_t i = 0; i < sizeof ASSETS / sizeof ASSETS[0]; i++) {
        static route_t files[sizeof ASSETS / sizeof ASSETS[0]];
        files[i] = (route_t){.uri = ASSETS[i].uri, .method = HTTP_GET, .handler = h_static, .ctx = (void *)&ASSETS[i]};
        add_route(&files[i]);
    }
    static const route_t routes[] = {
        {.uri = "/api/live", .method = HTTP_GET, .handler = h_live},
        {.uri = "/api/history", .method = HTTP_GET, .handler = h_history, .cost = 10},
        {.uri = "/api/login", .method = HTTP_POST, .handler = h_login, .cost = 10},
        {.uri = "/api/logout", .method = HTTP_POST, .handler = h_logout},
        {.uri = "/api/session", .method = HTTP_GET, .handler = h_session},
        {.uri = "/api/admin/password", .method = HTTP_POST, .handler = h_password},
        {.uri = "/api/admin/config", .method = HTTP_GET, .handler = h_config_get},
        {.uri = "/api/admin/config", .method = HTTP_POST, .handler = h_config_post},
        {.uri = "/api/admin/water/index", .method = HTTP_POST, .handler = h_water_index},
        {.uri = "/api/admin/water/log", .method = HTTP_GET, .handler = h_water_log},
        {.uri = "/api/admin/leak/ack", .method = HTTP_POST, .handler = h_leak_ack},
        {.uri = "/api/admin/reboot", .method = HTTP_POST, .handler = h_reboot},
        {.uri = "/api/admin/ota", .method = HTTP_POST, .handler = h_ota},
        {.uri = "/api/admin/diag", .method = HTTP_GET, .handler = h_diag},
        {.uri = "/api/admin/export.csv", .method = HTTP_GET, .handler = h_export},
        {.uri = "/api/admin/system", .method = HTTP_GET, .handler = h_system},
        {.uri = "/api/admin/sd/format", .method = HTTP_POST, .handler = h_sd_format},
        {.uri = "/api/admin/sd/remount", .method = HTTP_POST, .handler = h_sd_remount},
        {.uri = "/api/admin/anomalies", .method = HTTP_GET, .handler = h_anomalies},
        {.uri = "/api/admin/anomalies/fix", .method = HTTP_POST, .handler = h_anomaly_fix},
        {.uri = "/api/admin/anomalies/undo", .method = HTTP_POST, .handler = h_anomaly_undo},
        {.uri = "/api/admin/anomalies/linky_clear", .method = HTTP_POST, .handler = h_linky_events_clear},
        {.uri = "/api/admin/mqtt/test", .method = HTTP_POST, .handler = h_mqtt_test},
        {.uri = "/api/admin/mqtt/ca", .method = HTTP_GET, .handler = h_mqtt_ca_get},
        {.uri = "/api/admin/mqtt/ca", .method = HTTP_POST, .handler = h_mqtt_ca_post},
        {.uri = "/api/admin/crash", .method = HTTP_GET, .handler = h_crash_get},
        {.uri = "/api/admin/crash/clear", .method = HTTP_POST, .handler = h_crash_clear},
        {.uri = "/api/admin/backup", .method = HTTP_GET, .handler = h_backup},
        {.uri = "/api/admin/restore", .method = HTTP_POST, .handler = h_restore},
        {.uri = "/ws", .method = HTTP_GET, .handler = h_ws, .ws = true},
    };
    for (size_t i = 0; i < sizeof routes / sizeof routes[0]; i++) {
        add_route(&routes[i]);
    }
    xTaskCreatePinnedToCore(ws_push_task, "ws_push", 4096, NULL, 4, NULL, 0);
    sysinfo_start();
    ESP_LOGI(TAG, "web server started on core 0");
    return ESP_OK;
}
