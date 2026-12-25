#include "auth.h"
#include <string.h>
#include "sha256.h"
#include "nvs.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "auth";
#define NS "auth"
#define ITER 10000
#define MAX_SESSIONS 4
#define SESSION_US (30LL * 60 * 1000000)
#define MAX_FAILS 5
#define LOCK_US (30LL * 1000000)
#define DEFAULT_PASSWORD "admin"

typedef struct { char token[65]; int64_t expires; } session_t;

static session_t s_sess[MAX_SESSIONS];
static uint8_t s_salt[16], s_hash[32];
static bool s_default_pw;
static int s_fails;
static int64_t s_locked_until;
static SemaphoreHandle_t s_lock;

static bool ct_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
    return d == 0;
}

static esp_err_t store(const char *pw, bool is_default)
{
    uint8_t salt[16], hash[32];
    esp_fill_random(salt, sizeof salt);
    app_pbkdf2_sha256((const uint8_t *)pw, strlen(pw), salt, sizeof salt, ITER, hash, sizeof hash);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_set_blob(h, "salt", salt, sizeof salt);
    nvs_set_blob(h, "hash", hash, sizeof hash);
    nvs_set_u8(h, "mustchg", is_default);
    err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) {
        memcpy(s_salt, salt, sizeof salt);
        memcpy(s_hash, hash, sizeof hash);
        s_default_pw = is_default;
    }
    return err;
}

esp_err_t auth_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        size_t a = sizeof s_salt, b = sizeof s_hash;
        uint8_t mc = 1;
        bool ok = nvs_get_blob(h, "salt", s_salt, &a) == ESP_OK &&
                  nvs_get_blob(h, "hash", s_hash, &b) == ESP_OK;
        nvs_get_u8(h, "mustchg", &mc);
        nvs_close(h);
        if (ok) {
            s_default_pw = mc;
            return ESP_OK;
        }
    }
    ESP_LOGW(TAG, "no admin password set: default is \"" DEFAULT_PASSWORD "\" (change it in the settings)");
    return store(DEFAULT_PASSWORD, true);
}

bool auth_verify_password(const char *pw)
{
    uint8_t hash[32];
    app_pbkdf2_sha256((const uint8_t *)pw, strlen(pw), s_salt, sizeof s_salt, ITER, hash, sizeof hash);
    return ct_equal(hash, s_hash, sizeof hash);
}

auth_result_t auth_login(const char *pw, char *token, int *retry_after_s)
{
    int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (now < s_locked_until) {
        *retry_after_s = (int)((s_locked_until - now) / 1000000) + 1;
        xSemaphoreGive(s_lock);
        return AUTH_LOCKED;
    }
    xSemaphoreGive(s_lock);

    bool ok = auth_verify_password(pw);

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!ok) {
        if (++s_fails >= MAX_FAILS) {
            s_fails = 0;
            s_locked_until = now + LOCK_US;
            ESP_LOGW(TAG, "too many failed logins, locked for 30 s");
        }
        xSemaphoreGive(s_lock);
        return AUTH_BAD;
    }
    s_fails = 0;
    /* replace the oldest / expired session */
    int slot = 0;
    for (int i = 1; i < MAX_SESSIONS; i++) {
        if (s_sess[i].expires < s_sess[slot].expires) slot = i;
    }
    uint8_t rnd[32];
    esp_fill_random(rnd, sizeof rnd);
    for (int i = 0; i < 32; i++) snprintf(&s_sess[slot].token[2 * i], 3, "%02x", rnd[i]);
    s_sess[slot].expires = now + SESSION_US;
    strcpy(token, s_sess[slot].token);
    xSemaphoreGive(s_lock);
    return AUTH_OK;
}

void auth_logout(const char *token)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (token && strcmp(s_sess[i].token, token) == 0) memset(&s_sess[i], 0, sizeof s_sess[i]);
    }
    xSemaphoreGive(s_lock);
}

bool auth_check_token(const char *token)
{
    if (!token || strlen(token) != 64) return false;
    int64_t now = esp_timer_get_time();
    bool ok = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (s_sess[i].expires > now && ct_equal((const uint8_t *)s_sess[i].token, (const uint8_t *)token, 64)) {
            s_sess[i].expires = now + SESSION_US;     /* sliding timeout */
            ok = true;
        }
    }
    xSemaphoreGive(s_lock);
    return ok;
}

bool auth_default_password(void) { return s_default_pw; }

esp_err_t auth_set_password(const char *pw, const char *keep_token)
{
    if (strlen(pw) < 8) return ESP_ERR_INVALID_ARG;
    esp_err_t err = store(pw, false);
    if (err != ESP_OK) return err;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (!keep_token || strcmp(s_sess[i].token, keep_token) != 0) memset(&s_sess[i], 0, sizeof s_sess[i]);
    }
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

bool auth_request_token(httpd_req_t *req, char *token, size_t size)
{
    return httpd_req_get_cookie_val(req, "sid", token, &size) == ESP_OK;
}

bool auth_request_ok(httpd_req_t *req)
{
    char token[80];
    return auth_request_token(req, token, sizeof token) && auth_check_token(token);
}
