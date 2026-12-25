#include "history.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "sdkconfig.h"
#include "esp_partition.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "meter_state.h"
#include "app_config.h"
#include "water_store.h"
#include "history_sd.h"
#include "history_fix.h"
#include "history_resume.h"
#include "temp_logic.h"

static const char *TAG = "history";

#define SECTOR      4096u
#define REC_SIZE    sizeof(hist_rec_t)
#define PER_SECTOR  (SECTOR / REC_SIZE)
#define ERASED_SEQ  0xFFFFFFFFu
#define TIME_VALID  1700000000u

typedef struct {
    const char *name;
    uint32_t off, size;     /* inside the partition */
    uint32_t nslots;
    uint32_t head;          /* next slot to write */
    uint32_t count;         /* approximate number of valid records */
    uint32_t next_seq;
    bool have_last;
    hist_rec_t last;        /* most recent record */
} ring_t;

static const esp_partition_t *s_part;
/* ring sizes in KB; they must add up to the 'history' partition and never change on a device in use */
#if CONFIG_ESPTOOLPY_FLASHSIZE_16MB     /* partitions_16mb.csv, 9 MB */
#define MIN_KB  5120u
#define HOUR_KB 3584u
#define DAY_KB  512u
#else                                   /* partitions.csv, 16 MB */
#define MIN_KB  8192u
#define HOUR_KB 7168u
#define DAY_KB  1024u
#endif
static ring_t s_ring[HIST_RING_COUNT] = {
    [HIST_MIN]  = {.name = "min",  .off = 0,                          .size = MIN_KB * 1024},
    [HIST_HOUR] = {.name = "hour", .off = MIN_KB * 1024,              .size = HOUR_KB * 1024},
    [HIST_DAY]  = {.name = "day",  .off = (MIN_KB + HOUR_KB) * 1024,  .size = DAY_KB * 1024},
};
static SemaphoreHandle_t s_lock;

/* ------------------------------------------------------------ records */

static uint32_t rec_crc(const hist_rec_t *r)
{
    return esp_rom_crc32_le(0, (const uint8_t *)r, offsetof(hist_rec_t, crc));
}

static bool rec_valid(const hist_rec_t *r)
{
    return r->seq != ERASED_SEQ && r->crc == rec_crc(r);
}

static bool rec_erased(const hist_rec_t *r)
{
    const uint8_t *p = (const uint8_t *)r;
    for (size_t i = 0; i < REC_SIZE; i++) if (p[i] != 0xFF) return false;
    return true;
}

static esp_err_t ring_read(const ring_t *rg, uint32_t slot, hist_rec_t *r)
{
    return esp_partition_read(s_part, rg->off + slot * REC_SIZE, r, REC_SIZE);
}

/* Find the head of a ring after boot. */
static void ring_scan(ring_t *rg)
{
    rg->nslots = rg->size / REC_SIZE;
    uint32_t nsec = rg->size / SECTOR;
    uint32_t best_sec = UINT32_MAX, best_seq = 0, valid_secs = 0;
    hist_rec_t r;

    for (uint32_t s = 0; s < nsec; s++) {
        if (ring_read(rg, s * PER_SECTOR, &r) != ESP_OK) continue;
        if (!rec_valid(&r)) continue;
        valid_secs++;
        if (best_sec == UINT32_MAX || (int32_t)(r.seq - best_seq) > 0) {
            best_sec = s;
            best_seq = r.seq;
        }
    }
    rg->head = 0;
    rg->count = 0;
    rg->next_seq = 1;
    rg->have_last = false;
    if (best_sec == UINT32_MAX) {
        ESP_LOGI(TAG, "ring %s empty", rg->name);
        return;
    }
    uint32_t base = best_sec * PER_SECTOR, n_in_last = 0;
    rg->head = base;
    for (uint32_t i = 0; i < PER_SECTOR; i++) {
        if (ring_read(rg, base + i, &r) != ESP_OK) break;
        if (rec_erased(&r)) break;
        rg->head = base + i + 1;            /* torn records are skipped, never rewritten */
        if (rec_valid(&r)) {
            rg->last = r;
            rg->have_last = true;
            rg->next_seq = r.seq + 1;
            n_in_last++;
        }
    }
    if (rg->head >= rg->nslots) rg->head = 0;
    rg->count = (valid_secs - 1) * PER_SECTOR + n_in_last;
    ESP_LOGI(TAG, "ring %s: %lu records, head %lu, seq %lu", rg->name,
             (unsigned long)rg->count, (unsigned long)rg->head, (unsigned long)rg->next_seq);
}

static esp_err_t ring_append(ring_t *rg, hist_rec_t *r)
{
    if (rg->head % PER_SECTOR == 0) {
        esp_err_t err = esp_partition_erase_range(s_part, rg->off + rg->head * REC_SIZE, SECTOR);
        if (err != ESP_OK) return err;
        if (rg->count > rg->nslots - PER_SECTOR) rg->count = rg->nslots - PER_SECTOR;
    }
    r->seq = rg->next_seq++;
    r->crc = rec_crc(r);
    esp_err_t err = esp_partition_write(s_part, rg->off + rg->head * REC_SIZE, r, REC_SIZE);
    rg->head = (rg->head + 1) % rg->nslots;
    if (err == ESP_OK) {
        rg->count++;
        rg->last = *r;
        rg->have_last = true;
    }
    return err;
}

static int query_raw(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max)
{
    if (res >= HIST_RING_COUNT || max <= 0 || !s_part) return 0;
    ring_t *rg = &s_ring[res];
    int n = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    /* walk backwards from the newest record, reading one sector at a time */
    uint8_t *sec = heap_caps_malloc(SECTOR, MALLOC_CAP_DEFAULT);
    if (!sec) { xSemaphoreGive(s_lock); return 0; }
    uint32_t cached = UINT32_MAX;
    uint32_t slot = rg->head;
    uint32_t expect_seq = rg->next_seq;
    for (uint32_t k = 0; k < rg->nslots && n < max; k++) {
        slot = slot == 0 ? rg->nslots - 1 : slot - 1;
        uint32_t s = slot / PER_SECTOR;
        if (s != cached) {
            if (esp_partition_read(s_part, rg->off + s * SECTOR, sec, SECTOR) != ESP_OK) break;
            cached = s;
        }
        hist_rec_t *r = (hist_rec_t *)(sec + (slot % PER_SECTOR) * REC_SIZE);
        if (rec_erased(r)) break;
        if (!rec_valid(r)) continue;                  /* torn record */
        if ((int32_t)(expect_seq - r->seq) <= 0) break;  /* wrapped into newer data */
        expect_seq = r->seq;
        if (r->ts >= to) continue;
        if (r->ts < from) break;
        out[n++] = *r;
    }
    free(sec);
    xSemaphoreGive(s_lock);
    /* oldest first */
    for (int i = 0; i < n / 2; i++) {
        hist_rec_t t = out[i];
        out[i] = out[n - 1 - i];
        out[n - 1 - i] = t;
    }
    return n;
}

int history_query(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max)
{
    int n = query_raw(res, from, to, out, max);
    history_fix_apply(res, out, n);
    return n;
}

int history_query_forward(hist_res_t res, uint32_t from, hist_rec_t *out, int max)
{
    if (res >= HIST_RING_COUNT || max <= 0 || !s_part) return 0;
    ring_t *rg = &s_ring[res];
    int n = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!rg->have_last || rg->last.ts < from) {
        xSemaphoreGive(s_lock);
        return 0;
    }
    uint32_t nsec = rg->nslots / PER_SECTOR;
    uint32_t newest = rg->head == 0 ? rg->nslots - 1 : rg->head - 1;
    uint32_t head_sec = newest / PER_SECTOR;

    /* walk back over the first record of each sector to find where ts < from */
    uint32_t start_sec = head_sec, s = head_sec, last_seq = UINT32_MAX;
    hist_rec_t r;
    for (uint32_t k = 0; k < nsec; k++) {
        if (ring_read(rg, s * PER_SECTOR, &r) != ESP_OK || !rec_valid(&r)) break;
        if (last_seq != UINT32_MAX && (int32_t)(r.seq - last_seq) >= 0) break;  /* wrapped */
        last_seq = r.seq;
        start_sec = s;
        if (r.ts < from) break;
        s = s == 0 ? nsec - 1 : s - 1;
    }

    /* read forward up to the head */
    uint8_t *sec = heap_caps_malloc(SECTOR, MALLOC_CAP_DEFAULT);
    if (!sec) { xSemaphoreGive(s_lock); return 0; }
    uint32_t cached = UINT32_MAX;
    uint32_t slot = start_sec * PER_SECTOR;
    for (uint32_t k = 0; k < rg->nslots && n < max && slot != rg->head; k++) {
        uint32_t sc = slot / PER_SECTOR;
        if (sc != cached) {
            if (esp_partition_read(s_part, rg->off + sc * SECTOR, sec, SECTOR) != ESP_OK) break;
            cached = sc;
        }
        hist_rec_t *rp = (hist_rec_t *)(sec + (slot % PER_SECTOR) * REC_SIZE);
        if (rec_valid(rp) && rp->ts >= from) out[n++] = *rp;
        slot = (slot + 1) % rg->nslots;
    }
    free(sec);
    xSemaphoreGive(s_lock);
    return n;
}

int history_query_all(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max)
{
    int n = history_query(res, from, to, out, max);
    if (n == max || !history_sd_mounted()) return n;
    int n_flash = n;
    /* flash covers [out[0].ts, to): ask the card for what is older */
    uint32_t sd_to = n ? out[0].ts : to;
    if (sd_to <= from) return n;
    int room = max - n;
    hist_rec_t *older = heap_caps_malloc((size_t)room * sizeof(hist_rec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!older) return n;
    int m = history_sd_query(res, from, sd_to, older, room);
    if (m > 0) {
        memmove(out + m, out, (size_t)n * sizeof(hist_rec_t));
        memcpy(out, older, (size_t)m * sizeof(hist_rec_t));
        n += m;
        history_fix_apply(res, out, m);   /* the flash part is already corrected */
    }
    (void)n_flash;
    free(older);
    return n;
}

void history_ring_info(hist_res_t res, uint32_t *count, uint32_t *capacity)
{
    *count = s_ring[res].count;
    *capacity = s_ring[res].nslots;
}

/* ------------------------------------------------------------ aggregation */

typedef struct {
    uint32_t start;             /* bucket start (UTC) */
    bool active;
    bool linky_ok, water_ok;    /* start values known */
    uint64_t linky0, offpeak0, water0;
    bool tempo_ok;
    uint64_t tempo0[3];
    uint64_t tempo_prev[3];     /* counted in this bucket before a reboot */
    uint64_t papp_sum;
    uint32_t papp_n;
    uint16_t papp_max, iinst_max;
    bool linky_gap;             /* TIC missing at some point */
    bool temp_ok;
    float temp_min;
} bucket_t;

static bucket_t s_b[HIST_RING_COUNT];
static hist_totals_t s_month_closed, s_year_closed;   /* closed days of the current month / year */
static int s_tot_month = -1, s_tot_year = -1;
static SemaphoreHandle_t s_tot_lock;
static meter_state_t s_cur;                          /* last sampled state */

static uint32_t local_day_start(uint32_t t)
{
    time_t tt = t;
    struct tm tm;
    localtime_r(&tt, &tm);
    tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return (uint32_t)mktime(&tm);
}

static uint32_t bucket_start(hist_res_t res, uint32_t t)
{
    switch (res) {
    case HIST_MIN: return t - t % 60;
    case HIST_HOUR: return t - t % 3600;
    default: return local_day_start(t);
    }
}

static uint32_t bucket_end(hist_res_t res, uint32_t start)
{
    return res == HIST_MIN ? start + 60 : res == HIST_HOUR ? start + 3600 : local_day_start(start + 26 * 3600);
}

/* What this bucket already contained before a reboot: hours of the day, then
 * the minutes that no hour record covers yet. */
static void bucket_resume(hist_res_t res, uint32_t start, uint32_t now, hist_resume_t *s)
{
    memset(s, 0, sizeof *s);
    if (res == HIST_MIN || now <= start) return;
    const int max = 256;
    hist_rec_t *recs = heap_caps_malloc(max * sizeof(hist_rec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!recs) return;
    uint32_t from = start;
    if (res == HIST_DAY) {
        int n = query_raw(HIST_HOUR, start, now, recs, max);
        for (int i = 0; i < n; i++) hist_resume_add(s, &recs[i], 3600);
        if (n) from = recs[n - 1].ts + 3600;
    }
    int n = query_raw(HIST_MIN, from, now, recs, max);
    for (int i = 0; i < n; i++) hist_resume_add(s, &recs[i], 60);
    free(recs);
}

static void bucket_open(hist_res_t res, uint32_t start, const meter_state_t *st, const hist_resume_t *resume)
{
    bucket_t *b = &s_b[res];
    const ring_t *rg = &s_ring[res];
    memset(b, 0, sizeof *b);
    b->start = start;
    b->active = true;

    /* Continue from the end of the previous bucket, so consumption during a
     * reboot / power cut is attributed to the first bucket after it. */
    if (rg->have_last && rg->last.linky_total_wh) {
        b->linky_ok = true;
        b->linky0 = rg->last.linky_total_wh;
        b->offpeak0 = rg->last.offpeak_total_wh;
    }
    if (rg->have_last && (rg->last.flags & HIST_F_WATER)) {
        b->water_ok = true;
        b->water0 = rg->last.water_index_l;
        /* After a reboot, the index may have been corrected since that record:
         * shift the start value too, or the correction would count as consumption
         * (or wipe out what was consumed before it). */
        static bool s_opened[HIST_RING_COUNT];
        if (!s_opened[res]) {
            water_correction_t log[WATER_LOG_MAX];
            int n = water_store_get_log(log, WATER_LOG_MAX);
            int64_t d = water_corrections_since(log, n, bucket_end(res, rg->last.ts));
            if (d < 0 && (uint64_t)-d > b->water0) b->water_ok = false;
            else b->water0 += (uint64_t)d;
        }
        s_opened[res] = true;
    }
    if (resume && resume->n) {
        if (!b->linky_ok && resume->linky_ok) {
            b->linky_ok = true;
            b->linky0 = resume->linky0;
            b->offpeak0 = resume->offpeak0;
        }
        if (!b->water_ok && resume->water_ok) {
            water_correction_t log[WATER_LOG_MAX];
            int64_t d = water_corrections_since(log, water_store_get_log(log, WATER_LOG_MAX), resume->water_end);
            if (d >= 0 || (uint64_t)-d <= resume->water0) {
                b->water_ok = true;
                b->water0 = resume->water0 + (uint64_t)d;
            }
        }
        memcpy(b->tempo_prev, resume->tempo_wh, sizeof b->tempo_prev);
        b->papp_sum = resume->papp_sum;
        b->papp_n = resume->papp_n;
        b->papp_max = resume->papp_max;
        b->iinst_max = resume->iinst_max;
        b->linky_gap = resume->linky_gap;
        int t10;
        if (temp_unpack(resume->temp_min, &t10)) {
            b->temp_ok = true;
            b->temp_min = (float)t10 / 10.0f;
        }
    }
    if (st->tic_valid) {
        uint64_t tot = tic_total_wh(&st->tic);
        /* first boot, meter replaced or implausible gap (> 1 MWh): restart */
        if (!b->linky_ok || tot < b->linky0 || tot - b->linky0 > 1000000ull) {
            b->linky0 = tot;
            b->offpeak0 = meter_tic_offpeak_wh(&st->tic);
            b->linky_ok = true;
        }
    }
    if (st->tic_valid) b->tempo_ok = meter_tic_tempo_wh(&st->tic, b->tempo0);
    if (!b->water_ok || st->water_index_l < b->water0) {
        b->water_ok = true;
        b->water0 = st->water_index_l;
    }
}

static void bucket_values(const bucket_t *b, const meter_state_t *st, hist_rec_t *r)
{
    memset(r, 0, sizeof *r);
    r->ts = b->start;
    if (b->linky_ok && st->tic_valid) {
        uint64_t tot = tic_total_wh(&st->tic);
        uint64_t off = meter_tic_offpeak_wh(&st->tic);
        if (tot >= b->linky0) r->wh = (uint32_t)(tot - b->linky0);
        if (off >= b->offpeak0 && off - b->offpeak0 <= r->wh) r->wh_offpeak = (uint32_t)(off - b->offpeak0);
        r->linky_total_wh = tot;
        r->offpeak_total_wh = off;
        r->tariff = (uint8_t)meter_tic_tariff(&st->tic);
        uint64_t tw[3];
        if (b->tempo_ok && meter_tic_tempo_wh(&st->tic, tw)) {
            for (int c = 0; c < 3; c++) {
                uint64_t d = ((tw[c] >= b->tempo0[c] ? tw[c] - b->tempo0[c] : 0) + b->tempo_prev[c] + 5) / 10;
                r->tempo_daw[c] = d > 0xFFFF ? 0xFFFF : (uint16_t)d;
            }
        }
        if (!b->linky_gap) r->flags |= HIST_F_LINKY;
    }
    if (b->water_ok && st->water_index_l >= b->water0) {
        r->water_l = (uint32_t)(st->water_index_l - b->water0);
        r->water_index_l = st->water_index_l;
        r->flags |= HIST_F_WATER;
    }
    r->papp_avg = b->papp_n ? (uint16_t)(b->papp_sum / b->papp_n) : 0;
    r->papp_max = b->papp_max;
    r->iinst_max = b->iinst_max;
    r->temp_min = b->temp_ok ? temp_pack(b->temp_min) : 0;
}

static void bucket_sample(bucket_t *b, const meter_state_t *st)
{
    if (st->temp_ok && (!b->temp_ok || st->temp_c < b->temp_min)) {
        b->temp_ok = true;
        b->temp_min = st->temp_c;
    }
    if (!st->tic_valid || st->tic_lost) {
        b->linky_gap = true;
        return;
    }
    if (!b->linky_ok) {             /* TIC appeared after the bucket opened */
        b->linky_ok = true;
        b->linky0 = tic_total_wh(&st->tic);
        b->offpeak0 = meter_tic_offpeak_wh(&st->tic);
        b->linky_gap = true;
    }
    if (!b->tempo_ok) b->tempo_ok = meter_tic_tempo_wh(&st->tic, b->tempo0);
    uint32_t papp = st->tic.papp;
    b->papp_sum += papp;
    b->papp_n++;
    if (papp > b->papp_max) b->papp_max = papp > 0xFFFF ? 0xFFFF : (uint16_t)papp;
    uint16_t i = st->tic.iinst[0];
    if (st->tic.triphase) {
        for (int k = 1; k < 3; k++) if (st->tic.iinst[k] > i) i = st->tic.iinst[k];
    }
    if (i > b->iinst_max) b->iinst_max = i;
}

static void add_totals(hist_totals_t *t, const hist_rec_t *r)
{
    t->wh += r->wh;
    t->wh_offpeak += r->wh_offpeak;
    t->water_l += r->water_l;
    for (int c = 0; c < 3; c++) t->tempo_wh[c] += (uint64_t)r->tempo_daw[c] * 10;
}

/* Recompute totals of closed days for the current month and year. */
static void recompute_closed_totals(uint32_t now)
{
    time_t tt = now;
    struct tm tm;
    localtime_r(&tt, &tm);
    struct tm y = tm;
    y.tm_mon = 0; y.tm_mday = 1; y.tm_hour = y.tm_min = y.tm_sec = 0; y.tm_isdst = -1;
    uint32_t year_start = (uint32_t)mktime(&y);
    struct tm m = tm;
    m.tm_mday = 1; m.tm_hour = m.tm_min = m.tm_sec = 0; m.tm_isdst = -1;
    uint32_t month_start = (uint32_t)mktime(&m);

    const int max = 370;
    hist_rec_t *recs = heap_caps_malloc(max * sizeof(hist_rec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!recs) recs = malloc(max * sizeof(hist_rec_t));
    if (!recs) return;
    int n = history_query(HIST_DAY, year_start, local_day_start(now), recs, max);
    hist_totals_t ty = {0}, tmo = {0};
    for (int i = 0; i < n; i++) {
        add_totals(&ty, &recs[i]);
        if (recs[i].ts >= month_start) add_totals(&tmo, &recs[i]);
    }
    free(recs);
    xSemaphoreTake(s_tot_lock, portMAX_DELAY);
    s_year_closed = ty;
    s_month_closed = tmo;
    s_tot_month = tm.tm_mon;
    s_tot_year = tm.tm_year;
    xSemaphoreGive(s_tot_lock);
}

void history_totals_invalidate(void)
{
    xSemaphoreTake(s_tot_lock, portMAX_DELAY);
    s_tot_year = -1;          /* history_task recomputes within a second */
    xSemaphoreGive(s_tot_lock);
}

void history_get_totals(hist_totals_t *today, hist_totals_t *month, hist_totals_t *year)
{
    hist_rec_t r = {0};
    xSemaphoreTake(s_tot_lock, portMAX_DELAY);
    if (s_b[HIST_DAY].active) bucket_values(&s_b[HIST_DAY], &s_cur, &r);
    hist_totals_t t = {0};
    add_totals(&t, &r);
    if (today) *today = t;
    if (month) { *month = s_month_closed; month->wh += t.wh; month->wh_offpeak += t.wh_offpeak; month->water_l += t.water_l;
                 for (int c = 0; c < 3; c++) month->tempo_wh[c] += t.tempo_wh[c]; }
    if (year) { *year = s_year_closed; year->wh += t.wh; year->wh_offpeak += t.wh_offpeak; year->water_l += t.water_l;
                for (int c = 0; c < 3; c++) year->tempo_wh[c] += t.tempo_wh[c]; }
    xSemaphoreGive(s_tot_lock);
}

static void close_bucket(hist_res_t res, const meter_state_t *st, const app_config_t *cfg)
{
    hist_rec_t r;
    bucket_values(&s_b[res], st, &r);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = ring_append(&s_ring[res], &r);
    xSemaphoreGive(s_lock);
    if (err != ESP_OK) ESP_LOGE(TAG, "write %s failed: %s", s_ring[res].name, esp_err_to_name(err));
    (void)cfg;
}

static void history_task(void *arg)
{
    (void)arg;
    app_config_t cfg;
    uint64_t prev_water = 0;
    bool prev_water_set = false;
    meter_state_t prev = {0};
    bool prev_set = false;
    uint32_t next_scan = 0;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        uint32_t now = (uint32_t)time(NULL);
        meter_state_t st;
        meter_state_get(&st);
        app_config_get(&cfg);

        /* manual water index correction: shift bucket start values so the jump
         * is not counted as consumption */
        if (prev_water_set && st.water_index_l != prev_water) {
            int64_t d = (int64_t)st.water_index_l - (int64_t)prev_water;
            uint64_t max_plausible = 100;   /* 100 L in 1 s is impossible */
            if (d < 0 || (uint64_t)d > max_plausible) {
                ESP_LOGI(TAG, "water index jump %lld L: treated as a correction", (long long)d);
                for (int i = 0; i < HIST_RING_COUNT; i++) s_b[i].water0 += (uint64_t)d;
            }
        }
        prev_water = st.water_index_l;
        prev_water_set = true;

        /* Linky baseline change accepted by the TIC reader (meter replaced,
         * index reset): shift the bucket start values, the jump is not consumption */
        if (prev_set && st.tic_rebase_seq != prev.tic_rebase_seq && prev.tic_valid && st.tic_valid) {
            uint64_t a = tic_total_wh(&prev.tic), z = tic_total_wh(&st.tic);
            uint64_t da = z - a, doff = meter_tic_offpeak_wh(&st.tic) - meter_tic_offpeak_wh(&prev.tic);
            uint64_t t0[3], t1[3];
            bool tempo = meter_tic_tempo_wh(&prev.tic, t0) && meter_tic_tempo_wh(&st.tic, t1);
            xSemaphoreTake(s_tot_lock, portMAX_DELAY);
            for (int i = 0; i < HIST_RING_COUNT; i++) {
                s_b[i].linky0 += da;            /* modular arithmetic: also right for a decrease */
                s_b[i].offpeak0 += doff;
                if (tempo) for (int c = 0; c < 3; c++) s_b[i].tempo0[c] += t1[c] - t0[c];
            }
            xSemaphoreGive(s_tot_lock);
            history_linky_event_add(now, a, z);
            ESP_LOGW(TAG, "Linky index jump %llu -> %llu Wh: not counted as consumption",
                     (unsigned long long)a, (unsigned long long)z);
        }
        prev = st;
        prev_set = true;

        xSemaphoreTake(s_tot_lock, portMAX_DELAY);
        s_cur = st;
        xSemaphoreGive(s_tot_lock);

        if (now < TIME_VALID) continue;     /* wait for SNTP */

        for (int res = 0; res < HIST_RING_COUNT; res++) {
            uint32_t bs = bucket_start((hist_res_t)res, now);
            bucket_t *b = &s_b[res];
            if (!b->active) {
                hist_resume_t resume;
                bucket_resume((hist_res_t)res, bs, now, &resume);
                xSemaphoreTake(s_tot_lock, portMAX_DELAY);
                bucket_open((hist_res_t)res, bs, &st, &resume);
                xSemaphoreGive(s_tot_lock);
            } else if (bs != b->start) {
                close_bucket((hist_res_t)res, &st, &cfg);
                xSemaphoreTake(s_tot_lock, portMAX_DELAY);
                bucket_open((hist_res_t)res, bs, &st, NULL);
                xSemaphoreGive(s_tot_lock);
                if (res == HIST_DAY) recompute_closed_totals(now);
            }
            bucket_sample(b, &st);
        }
        if (s_tot_year < 0) recompute_closed_totals(now);
        /* look for aberrant values 2 min after boot, then every 6 h */
        if (next_scan == 0) next_scan = now + 120;
        else if ((int32_t)(now - next_scan) >= 0) {
            history_anomalies_scan();
            next_scan = now + 6 * 3600;
        }
        history_sd_tick(cfg.sd_export);   /* copies new hour / day records to the SD card */
    }
}

bool history_sd_present(void) { return history_sd_mounted(); }

esp_err_t history_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_tot_lock = xSemaphoreCreateMutex();
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "history");
    if (!s_part) {
        ESP_LOGE(TAG, "partition 'history' not found");
        return ESP_ERR_NOT_FOUND;
    }
    for (int i = 0; i < HIST_RING_COUNT; i++) {
        if (s_ring[i].off + s_ring[i].size > s_part->size) {
            ESP_LOGE(TAG, "partition too small for ring %s", s_ring[i].name);
            return ESP_ERR_INVALID_SIZE;
        }
        ring_scan(&s_ring[i]);
    }
    history_fix_init();
    history_sd_init();
    if (xTaskCreatePinnedToCore(history_task, "history", 6144, NULL, 3, NULL, 0) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}
