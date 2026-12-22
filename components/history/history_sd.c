#include "history_sd.h"
#include "temp_logic.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_rom_crc.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"

static const char *TAG = "sd";

#define TIME_MIN   1700000000u   /* nothing is older than the first valid clock */

static SemaphoreHandle_t s_lock;
static sd_state_t s_state = SD_ABSENT;
static bool s_write_ok;
static bool s_busy;
static uint32_t s_exported[HIST_RING_COUNT];
static uint32_t s_marker_seq;
static int64_t s_last_try_us;

bool history_sd_mounted(void) { return s_state == SD_MOUNTED; }

#if CONFIG_APP_SD_ENABLE
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#if CONFIG_IDF_TARGET_ESP32S3
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#else
#include "driver/sdmmc_host.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#endif

#define MOUNT "/sdcard"
#define ROOT  MOUNT "/HIST"
#define RETRY_US (300LL * 1000000)
#define BATCH 128

static sdmmc_card_t *s_card;

/* ------------------------------------------------------------ mount */

static esp_err_t do_mount(bool format_if_needed)
{
    const esp_vfs_fat_sdmmc_mount_config_t mc = {
        .format_if_mount_failed = format_if_needed,
        .max_files = 4,
        .allocation_unit_size = 32 * 1024,
    };
#if CONFIG_IDF_TARGET_ESP32S3
    /* ESP32-S3-ETH: slot wired for SPI, on its own bus (the W5500 has SPI2) */
    static bool bus_ok;
    if (!bus_ok) {
        const spi_bus_config_t bus = {
            .mosi_io_num = CONFIG_APP_SD_MOSI_GPIO,
            .miso_io_num = CONFIG_APP_SD_MISO_GPIO,
            .sclk_io_num = CONFIG_APP_SD_SCLK_GPIO,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = 4096,
        };
        esp_err_t err = spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "SD SPI bus: %s", esp_err_to_name(err));
            return err;
        }
        bus_ok = true;
    }
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.host_id = SPI3_HOST;
    dev.gpio_cs = CONFIG_APP_SD_CS_GPIO;
    return esp_vfs_fat_sdspi_mount(MOUNT, &host, &dev, &mc, &s_card);
#else
    /* ESP32-P4-ETH: 4-bit SDMMC, slot powered by an on-chip LDO */
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
#if CONFIG_APP_SD_LDO_CHAN >= 0
    static sd_pwr_ctrl_handle_t s_pwr;
    if (!s_pwr) {
        sd_pwr_ctrl_ldo_config_t ldo = {.ldo_chan_id = CONFIG_APP_SD_LDO_CHAN};
        if (sd_pwr_ctrl_new_on_chip_ldo(&ldo, &s_pwr) != ESP_OK) {
            ESP_LOGW(TAG, "SD power LDO init failed");
            return ESP_FAIL;
        }
    }
    host.pwr_ctrl_handle = s_pwr;
#endif
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();   /* slot 0: IOMUX pins 39-44 */
    slot.width = 4;
    return esp_vfs_fat_sdmmc_mount(MOUNT, &host, &slot, &mc, &s_card);
#endif
}

static void unmount(const char *why)
{
    if (s_state == SD_MOUNTED || s_state == SD_ERROR) {
        esp_vfs_fat_sdcard_unmount(MOUNT, s_card);
        s_card = NULL;
        ESP_LOGW(TAG, "card unmounted: %s", why);
    }
    s_state = SD_ABSENT;
    s_write_ok = false;
}

static void mkdirs(const char *path)
{
    char tmp[64];
    strlcpy(tmp, path, sizeof tmp);
    for (char *p = tmp + strlen(MOUNT) + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0775);
            *p = '/';
        }
    }
    mkdir(tmp, 0775);
}

/* ------------------------------------------------------------ markers (A/B) */

static uint32_t crc_str(const char *s, size_t n) { return esp_rom_crc32_le(0, (const uint8_t *)s, (uint32_t)n); }

static bool read_marker(const char *path, uint32_t *seq, uint32_t ts[HIST_RING_COUNT])
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[96] = "";
    bool ok = fgets(line, sizeof line, f) != NULL;
    fclose(f);
    if (!ok) return false;
    char *bar = strrchr(line, ';');
    if (!bar) return false;
    uint32_t crc = (uint32_t)strtoul(bar + 1, NULL, 16);
    if (crc != crc_str(line, (size_t)(bar - line))) return false;
    unsigned long a, b, c, d;
    if (sscanf(line, "%lu;%lu;%lu;%lu", &a, &b, &c, &d) != 4) return false;
    *seq = (uint32_t)a;
    ts[HIST_MIN] = (uint32_t)b;
    ts[HIST_HOUR] = (uint32_t)c;
    ts[HIST_DAY] = (uint32_t)d;
    return true;
}

static void load_markers(void)
{
    uint32_t sa = 0, sb = 0, ta[HIST_RING_COUNT] = {0}, tb[HIST_RING_COUNT] = {0};
    bool a = read_marker(ROOT "/MRK_A.TXT", &sa, ta);
    bool b = read_marker(ROOT "/MRK_B.TXT", &sb, tb);
    memset(s_exported, 0, sizeof s_exported);
    s_marker_seq = 0;
    if (a && (!b || (int32_t)(sa - sb) > 0)) { memcpy(s_exported, ta, sizeof ta); s_marker_seq = sa; }
    else if (b) { memcpy(s_exported, tb, sizeof tb); s_marker_seq = sb; }
    ESP_LOGI(TAG, "archive markers: min %lu, hour %lu, day %lu", (unsigned long)s_exported[0],
             (unsigned long)s_exported[1], (unsigned long)s_exported[2]);
}

static bool save_marker(void)
{
    s_marker_seq++;
    const char *path = (s_marker_seq & 1) ? ROOT "/MRK_A.TXT" : ROOT "/MRK_B.TXT";
    char line[96];
    int n = snprintf(line, sizeof line, "%lu;%lu;%lu;%lu", (unsigned long)s_marker_seq,
                     (unsigned long)s_exported[0], (unsigned long)s_exported[1], (unsigned long)s_exported[2]);
    char full[112];
    snprintf(full, sizeof full, "%s;%08lx\n", line, (unsigned long)crc_str(line, (size_t)n));
    FILE *f = fopen(path, "w");
    if (!f) return false;
    bool ok = fputs(full, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = (fclose(f) == 0) && ok;
    return ok;
}

/* ------------------------------------------------------------ CSV lines */

static const char HEADER[] =
    "ts;date;wh;wh_hc;eau_l;papp_moy_va;papp_max_va;iinst_max_a;index_linky_wh;index_hc_wh;index_eau_l;flags;"
    "tempo_bleu_wh;tempo_blanc_wh;tempo_rouge_wh;option;temp_min_c;crc\n";

static void file_for(hist_res_t res, uint32_t ts, char *dir, size_t dsz, char *file, size_t fsz)
{
    time_t t = ts;
    struct tm tm;
    localtime_r(&t, &tm);
    switch (res) {
    case HIST_MIN:
        snprintf(dir, dsz, ROOT "/MIN/%04d/%02d", tm.tm_year + 1900, tm.tm_mon + 1);
        snprintf(file, fsz, "%s/%02d.CSV", dir, tm.tm_mday);
        break;
    case HIST_HOUR:
        snprintf(dir, dsz, ROOT "/HEURE/%04d", tm.tm_year + 1900);
        snprintf(file, fsz, "%s/%02d.CSV", dir, tm.tm_mon + 1);
        break;
    default:
        snprintf(dir, dsz, ROOT "/JOUR");
        snprintf(file, fsz, "%s/%04d.CSV", dir, tm.tm_year + 1900);
        break;
    }
}

static int format_line(hist_res_t res, const hist_rec_t *r, char *buf, size_t sz)
{
    time_t t = r->ts;
    struct tm tm;
    localtime_r(&t, &tm);
    char date[24];
    strftime(date, sizeof date, res == HIST_DAY ? "%Y-%m-%d" : "%Y-%m-%d %H:%M", &tm);
    int n = snprintf(buf, sz, "%lu;%s;%lu;%lu;%lu;%u;%u;%u;%llu;%llu;%llu;%u;%lu;%lu;%lu;%u",
                     (unsigned long)r->ts, date, (unsigned long)r->wh, (unsigned long)r->wh_offpeak,
                     (unsigned long)r->water_l, r->papp_avg, r->papp_max, r->iinst_max,
                     (unsigned long long)r->linky_total_wh, (unsigned long long)r->offpeak_total_wh,
                     (unsigned long long)r->water_index_l, r->flags,
                     r->tempo_daw[0] * 10UL, r->tempo_daw[1] * 10UL, r->tempo_daw[2] * 10UL, r->tariff);
    int t10;                    /* files started before this column existed have shorter lines */
    if (temp_unpack(r->temp_min, &t10)) n += snprintf(buf + n, sz - (size_t)n, ";%.1f", t10 / 10.0);
    else n += snprintf(buf + n, sz - (size_t)n, ";");
    n += snprintf(buf + n, sz - (size_t)n, ";%08lx\n", (unsigned long)crc_str(buf, (size_t)n));
    return n;
}

static bool parse_line(char *line, hist_rec_t *r)
{
    char *bar = strrchr(line, ';');
    if (!bar || line[0] < '0' || line[0] > '9') return false;     /* header / garbage */
    uint32_t crc = (uint32_t)strtoul(bar + 1, NULL, 16);
    if (crc != crc_str(line, (size_t)(bar - line))) return false;   /* corrupted line */
    *bar = 0;                   /* older lines have no temperature: do not read the CRC as one */
    unsigned long ts, wh, hc, l;
    unsigned pa, pm, ii, fl, opt = 0;
    unsigned long tb = 0, tw = 0, tr = 0;
    unsigned long long lt, ht, wt;
    float temp = 0;
    char date[24];
    /* the date field contains a space for minute / hour lines: skip it as two tokens max */
    char *p = strchr(line, ';');
    if (!p) return false;
    char *q = strchr(p + 1, ';');
    if (!q) return false;
    (void)date;
    if (sscanf(line, "%lu", &ts) != 1) return false;
    int nf = sscanf(q + 1, "%lu;%lu;%lu;%u;%u;%u;%llu;%llu;%llu;%u;%lu;%lu;%lu;%u;%f",
                    &wh, &hc, &l, &pa, &pm, &ii, &lt, &ht, &wt, &fl, &tb, &tw, &tr, &opt, &temp);
    if (nf < 10) return false;
    memset(r, 0, sizeof *r);
    r->ts = (uint32_t)ts;
    r->wh = (uint32_t)wh;
    r->wh_offpeak = (uint32_t)hc;
    r->water_l = (uint32_t)l;
    r->papp_avg = (uint16_t)pa;
    r->papp_max = (uint16_t)pm;
    r->iinst_max = (uint16_t)ii;
    r->linky_total_wh = lt;
    r->offpeak_total_wh = ht;
    r->water_index_l = wt;
    r->flags = (uint16_t)fl;
    r->tempo_daw[0] = (uint16_t)(tb / 10);
    r->tempo_daw[1] = (uint16_t)(tw / 10);
    r->tempo_daw[2] = (uint16_t)(tr / 10);
    r->tariff = (uint8_t)opt;
    if (nf >= 15) r->temp_min = temp_pack(temp);
    return true;
}

/* ------------------------------------------------------------ export */

/* Appends records (oldest first, same resolution) to their files. */
static bool append_records(hist_res_t res, const hist_rec_t *recs, int n)
{
    char dir[48], file[64], cur[64] = "";
    char line[260];
    FILE *f = NULL;
    bool ok = true;
    for (int i = 0; i < n && ok; i++) {
        file_for(res, recs[i].ts, dir, sizeof dir, file, sizeof file);
        if (strcmp(file, cur) != 0) {
            if (f) {
                ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
                ok = (fclose(f) == 0) && ok;
                f = NULL;
                if (!ok) break;
            }
            mkdirs(dir);
            struct stat sb;
            bool is_new = stat(file, &sb) != 0;
            f = fopen(file, "a");
            if (!f) { ok = false; break; }
            if (is_new && fputs(HEADER, f) < 0) { ok = false; break; }
            strlcpy(cur, file, sizeof cur);
        }
        format_line(res, &recs[i], line, sizeof line);
        if (fputs(line, f) < 0) ok = false;
    }
    if (f) {
        bool c = fflush(f) == 0 && fsync(fileno(f)) == 0;
        c = (fclose(f) == 0) && c;
        ok = ok && c;
    }
    return ok;
}

static void export_step(void)
{
    static hist_rec_t *buf;
    if (!buf) buf = heap_caps_malloc(BATCH * sizeof(hist_rec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return;
    bool any = false, busy = false;
    for (int res = 0; res < HIST_RING_COUNT; res++) {
        int n = history_query_forward((hist_res_t)res, s_exported[res] + 1, buf, BATCH);
        if (n <= 0) continue;
        if (!append_records((hist_res_t)res, buf, n)) {
            s_state = SD_ERROR;
            s_write_ok = false;
            unmount("write error");
            return;
        }
        s_exported[res] = buf[n - 1].ts;
        any = true;
        if (n == BATCH) busy = true;          /* catching up */
    }
    s_busy = busy;
    if (any && !save_marker()) unmount("marker write error");
}

/* ------------------------------------------------------------ public */

static void after_mount(void)
{
    s_state = SD_MOUNTED;
    mkdirs(ROOT);
    /* write / read-back test so a read-only or broken card is reported */
    const char *probe = ROOT "/PROBE.TMP";
    const char pattern[] = "linky-eau sd probe 0123456789";
    char back[sizeof pattern] = {0};
    FILE *f = fopen(probe, "w");
    if (f) {
        fwrite(pattern, 1, sizeof pattern, f);
        fflush(f);
        fsync(fileno(f));
        fclose(f);
        f = fopen(probe, "r");
        if (f) {
            if (fread(back, 1, sizeof back, f) != sizeof back) back[0] = 0;
            fclose(f);
        }
        unlink(probe);
    }
    s_write_ok = memcmp(pattern, back, sizeof pattern) == 0;
    uint64_t total = 0, freeb = 0;
    esp_vfs_fat_info(MOUNT, &total, &freeb);
    if (!s_write_ok) {
        s_state = SD_ERROR;
        ESP_LOGE(TAG, "write test FAILED: card read-only or faulty, archive disabled");
        return;
    }
    ESP_LOGI(TAG, "microSD OK: %llu MB free of %llu MB", (unsigned long long)(freeb >> 20),
             (unsigned long long)(total >> 20));
    load_markers();
}

static void try_mount(bool quiet)
{
    s_last_try_us = esp_timer_get_time();
    if (quiet) {
        esp_log_level_set("sdmmc_common", ESP_LOG_NONE);
        esp_log_level_set("vfs_fat_sdmmc", ESP_LOG_NONE);
        esp_log_level_set("sdmmc_sd", ESP_LOG_NONE);
    }
    esp_err_t err = do_mount(false);
    if (err == ESP_OK) {
        after_mount();
    } else {
        /* ESP_FAIL after the card answered = no FAT filesystem (exFAT, blank...) */
        s_state = (err == ESP_FAIL) ? SD_NO_FS : SD_ABSENT;
        if (!quiet) {
            ESP_LOGI(TAG, "%s", s_state == SD_NO_FS
                     ? "card found but not FAT32 (exFAT?): format it from the admin page"
                     : "no microSD card");
        }
    }
}

void history_sd_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    try_mount(false);
    xSemaphoreGive(s_lock);
}

void history_sd_tick(bool enabled)
{
    if (!s_lock || xSemaphoreTake(s_lock, 0) != pdTRUE) return;   /* format in progress */
    if (s_state == SD_MOUNTED) {
        if (enabled && s_write_ok) export_step();
    } else if (esp_timer_get_time() - s_last_try_us > RETRY_US) {
        if (s_state == SD_ERROR || s_card) unmount("retry");
        try_mount(true);
    }
    xSemaphoreGive(s_lock);
}

int history_sd_query(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max)
{
    if (s_state != SD_MOUNTED || max <= 0 || to <= from) return 0;
    if (from < TIME_MIN) from = TIME_MIN;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = 0, head = 0;                       /* circular: keeps the newest max */
    char dir[48], file[64], prev[64] = "", line[260];
    /* step through the period file by file */
    uint32_t step = res == HIST_MIN ? 86400 : res == HIST_HOUR ? 28 * 86400 : 365 * 86400;
    for (uint64_t t = from; ; t += step) {
        uint32_t tt = t < to ? (uint32_t)t : to - 1;
        file_for(res, tt, dir, sizeof dir, file, sizeof file);
        if (strcmp(file, prev) != 0) {
            strlcpy(prev, file, sizeof prev);
            FILE *f = fopen(file, "r");
            if (f) {
                hist_rec_t r;
                while (fgets(line, sizeof line, f)) {
                    if (!parse_line(line, &r) || r.ts < from || r.ts >= to) continue;
                    if (n < max) out[n++] = r;
                    else { out[head] = r; head = (head + 1) % max; }
                }
                fclose(f);
            }
        }
        if (tt >= to - 1) break;
    }
    xSemaphoreGive(s_lock);
    if (n == max && head) {                    /* rotate the circular buffer: oldest first */
        hist_rec_t *tmp = heap_caps_malloc((size_t)head * sizeof(hist_rec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (tmp) {
            memcpy(tmp, out, (size_t)head * sizeof(hist_rec_t));
            memmove(out, out + head, (size_t)(max - head) * sizeof(hist_rec_t));
            memcpy(out + max - head, tmp, (size_t)head * sizeof(hist_rec_t));
            free(tmp);
        }
    }
    return n;
}

esp_err_t history_sd_format(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_busy = true;
    esp_err_t err;
    ESP_LOGW(TAG, "formatting card (FAT32)...");
    if (s_state == SD_MOUNTED || s_state == SD_ERROR) {
        esp_vfs_fat_mount_config_t cfg = {.max_files = 4, .allocation_unit_size = 32 * 1024};
        err = esp_vfs_fat_sdcard_format_cfg(MOUNT, s_card, &cfg);
        if (err == ESP_OK) after_mount();
    } else {
        err = do_mount(true);            /* formats because mounting fails */
        if (err == ESP_OK) after_mount();
        else s_state = SD_ABSENT;
    }
    memset(s_exported, 0, sizeof s_exported);   /* refill the archive from flash */
    s_marker_seq = 0;
    s_busy = false;
    ESP_LOGW(TAG, "format %s", err == ESP_OK ? "done" : esp_err_to_name(err));
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t history_sd_remount(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    unmount("remount requested");
    try_mount(false);
    esp_err_t err = s_state == SD_MOUNTED ? ESP_OK : ESP_FAIL;
    xSemaphoreGive(s_lock);
    return err;
}

void history_sd_status(sd_status_t *st)
{
    memset(st, 0, sizeof *st);
    st->state = s_state;
    st->write_ok = s_write_ok;
    st->busy = s_busy;
    memcpy(st->exported_ts, s_exported, sizeof s_exported);
    if (s_state == SD_MOUNTED) esp_vfs_fat_info(MOUNT, &st->total_bytes, &st->free_bytes);
    for (int i = 0; i < HIST_RING_COUNT; i++) {
        uint32_t cnt, cap;
        history_ring_info((hist_res_t)i, &cnt, &cap);
        (void)cap;
        st->pending[i] = 0;
        if (s_state == SD_MOUNTED) {
            /* rough estimate: bucket length per resolution */
            uint32_t len = i == HIST_MIN ? 60 : i == HIST_HOUR ? 3600 : 86400;
            uint32_t now = (uint32_t)time(NULL);
            uint32_t last = s_exported[i] ? s_exported[i] : now - cnt * len;
            st->pending[i] = now > last + len ? (now - last) / len - 1 : 0;
            if (st->pending[i] > cnt) st->pending[i] = cnt;
        }
    }
}

#else
void history_sd_init(void) {}
void history_sd_tick(bool enabled) { (void)enabled; }
int history_sd_query(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max)
{ (void)res; (void)from; (void)to; (void)out; (void)max; return 0; }
esp_err_t history_sd_format(void) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t history_sd_remount(void) { return ESP_ERR_NOT_SUPPORTED; }
void history_sd_status(sd_status_t *st) { memset(st, 0, sizeof *st); }
#endif
