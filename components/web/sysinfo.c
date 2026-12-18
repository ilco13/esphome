/*
 * System metrics for the admin page: per-core and per-task CPU load (sampled
 * every 2 s, 2 min of history), RAM / PSRAM, flash and microSD usage.
 */
#include "sysinfo.h"
#include <string.h>
#include <stdlib.h>
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_ota_ops.h"
#include "esp_image_format.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "history.h"
#include "history_sd.h"

#define PERIOD_MS 2000
#define HIST_LEN 60
#define MAX_TASKS 48

typedef struct {
    UBaseType_t num;
    configRUN_TIME_COUNTER_TYPE rt;
} prev_t;

typedef struct {
    char name[configMAX_TASK_NAME_LEN];
    int core;
    UBaseType_t prio;
    float pct;
    uint32_t stack_free;
} task_load_t;

static SemaphoreHandle_t s_lock;
static float s_core[2][HIST_LEN];     /* circular, % */
static int s_head, s_count;
static task_load_t s_tasks[MAX_TASKS];
static int s_ntasks;

#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS && CONFIG_FREERTOS_USE_TRACE_FACILITY
static void sampler(void *arg)
{
    (void)arg;
    static prev_t prev[MAX_TASKS];
    static TaskStatus_t ts[MAX_TASKS];
    int nprev = 0;
    int64_t last_us = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(PERIOD_MS));
        configRUN_TIME_COUNTER_TYPE total;
        UBaseType_t n = uxTaskGetSystemState(ts, MAX_TASKS, &total);
        int64_t now = esp_timer_get_time();
        float elapsed = (float)(now - last_us);   /* run-time counter is in µs */
        last_us = now;
        float idle[2] = {0, 0};
        task_load_t tl[MAX_TASKS];
        int nt = 0;
        for (UBaseType_t i = 0; i < n; i++) {
            configRUN_TIME_COUNTER_TYPE before = ts[i].ulRunTimeCounter;
            for (int k = 0; k < nprev; k++) {
                if (prev[k].num == ts[i].xTaskNumber) { before = prev[k].rt; break; }
            }
            float pct = elapsed > 0 ? 100.0f * (float)(ts[i].ulRunTimeCounter - before) / elapsed : 0;
            if (pct > 100) pct = 100;
            int core = ts[i].xCoreID == tskNO_AFFINITY ? -1 : (int)ts[i].xCoreID;
            if (strncmp(ts[i].pcTaskName, "IDLE", 4) == 0 && core >= 0 && core < 2) idle[core] += pct;
            if (nt < MAX_TASKS) {
                strlcpy(tl[nt].name, ts[i].pcTaskName, sizeof tl[nt].name);
                tl[nt].core = core;
                tl[nt].prio = ts[i].uxCurrentPriority;
                tl[nt].pct = pct;
                tl[nt].stack_free = ts[i].usStackHighWaterMark;
                nt++;
            }
        }
        nprev = 0;
        for (UBaseType_t i = 0; i < n && nprev < MAX_TASKS; i++) {
            prev[nprev].num = ts[i].xTaskNumber;
            prev[nprev].rt = ts[i].ulRunTimeCounter;
            nprev++;
        }
        xSemaphoreTake(s_lock, portMAX_DELAY);
        for (int c = 0; c < 2; c++) {
            float load = 100.0f - idle[c];
            s_core[c][s_head] = load < 0 ? 0 : load;
        }
        s_head = (s_head + 1) % HIST_LEN;
        if (s_count < HIST_LEN) s_count++;
        memcpy(s_tasks, tl, sizeof(task_load_t) * (size_t)nt);
        s_ntasks = nt;
        xSemaphoreGive(s_lock);
    }
}
#endif

void sysinfo_start(void)
{
    s_lock = xSemaphoreCreateMutex();
#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS && CONFIG_FREERTOS_USE_TRACE_FACILITY
    xTaskCreatePinnedToCore(sampler, "cpu_stats", 3072, NULL, 2, NULL, 0);
#endif
}

static cJSON *usage(cJSON *parent, const char *name, double used, double total)
{
    cJSON *o = cJSON_AddObjectToObject(parent, name);
    cJSON_AddNumberToObject(o, "used", used);
    cJSON_AddNumberToObject(o, "total", total);
    return o;
}

cJSON *sysinfo_json(void)
{
    cJSON *o = cJSON_CreateObject();

    /* CPU */
    cJSON *cpu = cJSON_AddObjectToObject(o, "cpu");
    cJSON_AddNumberToObject(cpu, "period_s", PERIOD_MS / 1000);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int c = 0; c < 2; c++) {
        cJSON *a = cJSON_AddArrayToObject(cpu, c ? "core1" : "core0");
        for (int i = 0; i < s_count; i++) {
            int idx = (s_head - s_count + i + HIST_LEN) % HIST_LEN;
            cJSON_AddItemToArray(a, cJSON_CreateNumber((int)(s_core[c][idx] * 10) / 10.0));
        }
    }
    cJSON *tasks = cJSON_AddArrayToObject(o, "tasks");
    for (int i = 0; i < s_ntasks; i++) {
        cJSON *t = cJSON_CreateObject();
        cJSON_AddStringToObject(t, "name", s_tasks[i].name);
        cJSON_AddNumberToObject(t, "core", s_tasks[i].core);
        cJSON_AddNumberToObject(t, "prio", s_tasks[i].prio);
        cJSON_AddNumberToObject(t, "cpu_pct", (int)(s_tasks[i].pct * 10) / 10.0);
        cJSON_AddNumberToObject(t, "stack_free", s_tasks[i].stack_free);
        cJSON_AddItemToArray(tasks, t);
    }
    xSemaphoreGive(s_lock);

    /* memory */
    size_t it = heap_caps_get_total_size(MALLOC_CAP_INTERNAL), ifree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t pt = heap_caps_get_total_size(MALLOC_CAP_SPIRAM), pfree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    cJSON *ram = usage(o, "ram", (double)(it - ifree), (double)it);
    cJSON_AddNumberToObject(ram, "min_free", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    usage(o, "psram", (double)(pt - pfree), (double)pt);

    /* firmware partition */
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_partition_pos_t pos = {.offset = run->address, .size = run->size};
    esp_image_metadata_t md = {0};
    if (esp_image_get_metadata(&pos, &md) == ESP_OK) usage(o, "firmware", md.image_len, run->size);

    /* history rings in flash */
    cJSON *rings = cJSON_AddArrayToObject(o, "rings");
    static const char *const names[] = {"min", "hour", "day"};
    double hu = 0, ht = 0;
    for (int i = 0; i < HIST_RING_COUNT; i++) {
        uint32_t cnt, cap;
        history_ring_info((hist_res_t)i, &cnt, &cap);
        cJSON *r = cJSON_CreateObject();
        cJSON_AddStringToObject(r, "ring", names[i]);
        cJSON_AddNumberToObject(r, "count", cnt);
        cJSON_AddNumberToObject(r, "capacity", cap);
        cJSON_AddItemToArray(rings, r);
        hu += (double)cnt * sizeof(hist_rec_t);
        ht += (double)cap * sizeof(hist_rec_t);
    }
    usage(o, "flash_history", hu, ht);

    /* NVS (settings) */
    nvs_stats_t ns;
    if (nvs_get_stats(NULL, &ns) == ESP_OK) usage(o, "nvs", ns.used_entries, ns.total_entries);

    /* microSD */
    sd_status_t sd;
    history_sd_status(&sd);
    static const char *const st[] = {"absent", "no_fs", "mounted", "error"};
    cJSON *s = cJSON_AddObjectToObject(o, "sd");
    cJSON_AddStringToObject(s, "state", st[sd.state]);
    cJSON_AddNumberToObject(s, "used", (double)(sd.total_bytes - sd.free_bytes));
    cJSON_AddNumberToObject(s, "total", (double)sd.total_bytes);
    cJSON_AddBoolToObject(s, "write_ok", sd.write_ok);
    cJSON_AddBoolToObject(s, "busy", sd.busy);
    cJSON *ex = cJSON_AddArrayToObject(s, "exported_ts");
    cJSON *pe = cJSON_AddArrayToObject(s, "pending");
    for (int i = 0; i < HIST_RING_COUNT; i++) {
        cJSON_AddItemToArray(ex, cJSON_CreateNumber(sd.exported_ts[i]));
        cJSON_AddItemToArray(pe, cJSON_CreateNumber(sd.pending[i]));
    }
    return o;
}
