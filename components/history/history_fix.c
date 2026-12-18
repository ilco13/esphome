/*
 * Aberrant values in the history.
 *
 * Detection: a record is aberrant when its consumption exceeds what is
 * physically possible over its interval (the interval since the previous
 * record, so consumption accumulated during a power cut is not flagged):
 *   - electricity: ISOUSC x 230 V x phases x 1.5
 *   - water: max(pulse rate limit, 3 L/s) x 1.5
 * The replacement proposed to the user is the median of the neighbouring
 * records (non-aberrant ones), scaled to the interval.
 *
 * Correction: user-approved, stored in NVS as "remove N Wh / L from the
 * records containing [t0, t1)", applied at read time. The rings are never
 * rewritten, so a correction can always be undone.
 */
#include "history_fix.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "meter_state.h"
#include "app_config.h"

static const char *TAG = "hist_fix";
#define NS "hist_fix"

static SemaphoreHandle_t s_lock;
static hist_fix_t s_fix[HFIX_MAX];
static int s_nfix;
static hist_linky_event_t s_evt[HFIX_EVT_MAX];
static int s_nevt;

#define ANOM_MAX 48
static hist_anomaly_t s_anom[ANOM_MAX];
static int s_nanom;

static void save_blob(const char *key, const void *data, size_t len)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
    esp_err_t e = len ? nvs_set_blob(h, key, data, len) : nvs_erase_key(h, key);
    if (e == ESP_OK || e == ESP_ERR_NVS_NOT_FOUND) nvs_commit(h);
    else ESP_LOGE(TAG, "save %s: %s", key, esp_err_to_name(e));
    nvs_close(h);
}

void history_fix_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return;
    size_t len = sizeof s_fix;
    if (nvs_get_blob(h, "fix", s_fix, &len) == ESP_OK) s_nfix = (int)(len / sizeof(hist_fix_t));
    len = sizeof s_evt;
    if (nvs_get_blob(h, "evt", s_evt, &len) == ESP_OK) s_nevt = (int)(len / sizeof(hist_linky_event_t));
    nvs_close(h);
    ESP_LOGI(TAG, "%d corrections, %d Linky events", s_nfix, s_nevt);
}

/* end of the interval of a record */
static uint32_t rec_end(hist_res_t res, uint32_t ts)
{
    if (res == HIST_MIN) return ts + 60;
    if (res == HIST_HOUR) return ts + 3600;
    time_t t = ts + 26 * 3600;          /* local day: next local midnight (DST-safe) */
    struct tm tm;
    localtime_r(&t, &tm);
    tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return (uint32_t)mktime(&tm);
}

static void remove_elec(hist_rec_t *r, uint32_t amount)
{
    uint32_t a = amount > r->wh ? r->wh : amount;
    r->wh -= a;
    if (r->wh_offpeak > r->wh) r->wh_offpeak = r->wh;
    /* Tempo: remove from the colours, largest first */
    uint32_t left = (a + 5) / 10;
    while (left) {
        int k = 0;
        for (int c = 1; c < 3; c++) if (r->tempo_daw[c] > r->tempo_daw[k]) k = c;
        if (!r->tempo_daw[k]) break;
        uint32_t d = left < r->tempo_daw[k] ? left : r->tempo_daw[k];
        r->tempo_daw[k] -= (uint16_t)d;
        left -= d;
    }
}

void history_fix_apply(hist_res_t res, hist_rec_t *r, int n)
{
    if (!s_lock || n <= 0) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int f = 0; f < s_nfix; f++) {
        const hist_fix_t *x = &s_fix[f];
        if (x->ignored || !x->amount) continue;
        for (int i = 0; i < n; i++) {
            if (x->t0 < r[i].ts || x->t1 > rec_end(res, r[i].ts)) continue;
            if (x->kind == HFIX_ELEC) remove_elec(&r[i], x->amount);
            else r[i].water_l -= x->amount > r[i].water_l ? r[i].water_l : x->amount;
        }
    }
    xSemaphoreGive(s_lock);
}

/* ---------------------------------------------------------------- scan */

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

/* covered: an anomaly or an "ignored" entry of that kind already lies inside [t0, t1) */
static bool covered(const hist_anomaly_t *list, int n, uint8_t kind, uint32_t t0, uint32_t t1)
{
    for (int i = 0; i < n; i++)
        if (list[i].kind == kind && list[i].t0 >= t0 && list[i].t0 < t1) return true;
    for (int i = 0; i < s_nfix; i++)
        if (s_fix[i].kind == kind && s_fix[i].t0 >= t0 && s_fix[i].t0 < t1) return true;
    return false;
}

#define CHUNK 2048
#define NB 3                      /* neighbours on each side for the median */

int history_anomalies_scan(void)
{
    if (!s_lock) return 0;
    app_config_t cfg;
    app_config_get(&cfg);
    meter_state_t st;
    meter_state_get(&st);

    double amps = 90, phases = 3;  /* unknown meter: most permissive */
    if (st.tic_valid) {
        if (st.tic.isousc) amps = st.tic.isousc;
        phases = st.tic.triphase ? 3 : 1;
    }
    double elec_wps = amps * 230.0 * phases * 1.5 / 3600.0;          /* Wh per second */
    double rate = cfg.pulse_max_rate_x10 / 10.0;
    if (rate < 3) rate = 3;
    double water_lps = rate * (cfg.liters_per_pulse ? cfg.liters_per_pulse : 1) * 1.5;

    hist_rec_t *buf = heap_caps_malloc(CHUNK * sizeof(hist_rec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    hist_anomaly_t *found = heap_caps_calloc(ANOM_MAX, sizeof(hist_anomaly_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf || !found) { free(buf); free(found); return s_nanom; }
    int nf = 0;

    xSemaphoreTake(s_lock, portMAX_DELAY);    /* s_fix stable during the scan */
    for (int res = HIST_MIN; res < HIST_RING_COUNT && nf < ANOM_MAX; res++) {
        uint32_t from = 0, prev_end = 0;
        for (;;) {
            xSemaphoreGive(s_lock);
            int n = history_query_forward((hist_res_t)res, from, buf, CHUNK);
            xSemaphoreTake(s_lock, portMAX_DELAY);
            if (n <= 0) break;
            /* apply corrections (inline: s_lock is held) */
            for (int f = 0; f < s_nfix; f++) {
                const hist_fix_t *x = &s_fix[f];
                if (x->ignored || !x->amount) continue;
                for (int i = 0; i < n; i++) {
                    if (x->t0 < buf[i].ts || x->t1 > rec_end((hist_res_t)res, buf[i].ts)) continue;
                    if (x->kind == HFIX_ELEC) remove_elec(&buf[i], x->amount);
                    else buf[i].water_l -= x->amount > buf[i].water_l ? buf[i].water_l : x->amount;
                }
            }
            for (int i = 0; i < n && nf < ANOM_MAX; i++) {
                const hist_rec_t *r = &buf[i];
                uint32_t end = rec_end((hist_res_t)res, r->ts);
                uint32_t nominal = end - r->ts;
                uint32_t dur = (prev_end && prev_end < r->ts) ? end - prev_end : nominal;
                prev_end = end;
                for (int k = HFIX_ELEC; k <= HFIX_WATER; k++) {
                    uint32_t v = k == HFIX_ELEC ? r->wh : r->water_l;
                    double lim = (k == HFIX_ELEC ? elec_wps : water_lps) * dur + (k == HFIX_ELEC ? 50 : 5);
                    if (v <= lim) continue;
                    if (covered(found, nf, (uint8_t)k, r->ts, end)) continue;
                    /* median of the plausible neighbours, per nominal interval */
                    uint32_t nb[2 * NB];
                    int m = 0;
                    for (int j = i - NB; j <= i + NB; j++) {
                        if (j < 0 || j >= n || j == i) continue;
                        uint32_t w = k == HFIX_ELEC ? buf[j].wh : buf[j].water_l;
                        double lj = (k == HFIX_ELEC ? elec_wps : water_lps) * nominal;
                        if (w <= lj) nb[m++] = w;
                    }
                    uint32_t med = 0;
                    if (m) { qsort(nb, (size_t)m, sizeof nb[0], cmp_u32); med = nb[m / 2]; }
                    hist_anomaly_t *a = &found[nf++];
                    a->t0 = r->ts;
                    a->t1 = end;
                    a->kind = (uint8_t)k;
                    a->res = (uint8_t)res;
                    a->value = v;
                    a->proposed = med > v ? v : med;
                    a->limit = (uint32_t)lim;
                    if (nf >= ANOM_MAX) break;
                }
            }
            if (n < CHUNK) break;
            from = buf[n - 1].ts + 1;
        }
    }
    memcpy(s_anom, found, (size_t)nf * sizeof *found);
    s_nanom = nf;
    xSemaphoreGive(s_lock);
    free(buf);
    free(found);
    if (nf) ESP_LOGW(TAG, "%d aberrant value(s) in the history", nf);
    return nf;
}

int history_anomalies(hist_anomaly_t *out, int max)
{
    if (!s_lock) return 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_nanom;
    if (out) {
        if (n > max) n = max;
        memcpy(out, s_anom, (size_t)n * sizeof *out);
    }
    xSemaphoreGive(s_lock);
    return n;
}

int history_fixes(hist_fix_t *out, int max)
{
    if (!s_lock) return 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_nfix > max ? max : s_nfix;
    memcpy(out, s_fix, (size_t)n * sizeof *out);
    xSemaphoreGive(s_lock);
    return n;
}

static void drop_anomaly(uint32_t t0, uint8_t kind)
{
    for (int i = 0; i < s_nanom; i++) {
        if (s_anom[i].t0 == t0 && s_anom[i].kind == kind) {
            memmove(&s_anom[i], &s_anom[i + 1], (size_t)(s_nanom - i - 1) * sizeof s_anom[0]);
            s_nanom--;
            i--;
        }
    }
}

esp_err_t history_fix_add(uint32_t t0, uint32_t t1, uint8_t kind, uint8_t res, uint32_t amount, bool ignore)
{
    if (!s_lock || t1 <= t0 || (kind != HFIX_ELEC && kind != HFIX_WATER)) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int i;
    for (i = 0; i < s_nfix; i++) if (s_fix[i].t0 == t0 && s_fix[i].kind == kind) break;
    if (i == s_nfix) {
        if (s_nfix == HFIX_MAX) { xSemaphoreGive(s_lock); return ESP_ERR_NO_MEM; }
        s_nfix++;
    }
    s_fix[i] = (hist_fix_t){.t0 = t0, .t1 = t1, .kind = kind, .res = res, .ignored = ignore, .amount = ignore ? 0 : amount};
    drop_anomaly(t0, kind);
    save_blob("fix", s_fix, (size_t)s_nfix * sizeof s_fix[0]);
    xSemaphoreGive(s_lock);
    history_totals_invalidate();
    ESP_LOGI(TAG, "%s %s at %lu: %lu", ignore ? "ignored" : "correction", kind == HFIX_ELEC ? "elec" : "water",
             (unsigned long)t0, (unsigned long)amount);
    return ESP_OK;
}

esp_err_t history_fix_remove(uint32_t t0, uint8_t kind)
{
    if (!s_lock) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool hit = false;
    for (int i = 0; i < s_nfix; i++) {
        if (s_fix[i].t0 == t0 && s_fix[i].kind == kind) {
            memmove(&s_fix[i], &s_fix[i + 1], (size_t)(s_nfix - i - 1) * sizeof s_fix[0]);
            s_nfix--;
            hit = true;
            break;
        }
    }
    if (hit) save_blob("fix", s_fix, (size_t)s_nfix * sizeof s_fix[0]);
    xSemaphoreGive(s_lock);
    if (!hit) return ESP_ERR_NOT_FOUND;
    history_totals_invalidate();
    history_anomalies_scan();         /* the value may be proposed again */
    return ESP_OK;
}

void history_linky_event_add(uint32_t ts, uint64_t from_wh, uint64_t to_wh)
{
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_nevt == HFIX_EVT_MAX) {
        memmove(&s_evt[0], &s_evt[1], (HFIX_EVT_MAX - 1) * sizeof s_evt[0]);
        s_nevt--;
    }
    s_evt[s_nevt++] = (hist_linky_event_t){.ts = ts, .from_wh = from_wh, .to_wh = to_wh};
    save_blob("evt", s_evt, (size_t)s_nevt * sizeof s_evt[0]);
    xSemaphoreGive(s_lock);
}

int history_linky_events(hist_linky_event_t *out, int max)
{
    if (!s_lock) return 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_nevt > max ? max : s_nevt;
    memcpy(out, s_evt, (size_t)n * sizeof *out);
    xSemaphoreGive(s_lock);
    return n;
}

esp_err_t history_linky_events_clear(void)
{
    if (!s_lock) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_nevt = 0;
    save_blob("evt", NULL, 0);
    xSemaphoreGive(s_lock);
    return ESP_OK;
}
