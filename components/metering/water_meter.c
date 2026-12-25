/*
 * Water meter with a pulse output (1 pulse = 1 L by default).
 *
 *  - gptimer ISR at 1 kHz, in IRAM and cache-safe: samples the pulse and
 *    tamper inputs, runs the integrator debounce and the max-rate check, and
 *    increments the pulse counter. Allocated from core 1.
 *  - water_task (core 1): index, flow rate, leak and tamper alarms -> meter_state.
 *  - persist_task (core 0): writes the index to NVS (every 10 L or 5 min after
 *    a change) so flash writes never happen on the metering core.
 */
#include <string.h>
#include <time.h>
#include "metering.h"
#include "meter_state.h"
#include "app_config.h"
#include "water_logic.h"
#include "water_store.h"
#include "driver/gptimer.h"
#include "driver/gpio.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "water";

#define WATER_TASK_PRIO   21
#define PERSIST_TASK_PRIO 4
#define PERSIST_EVERY_L   10
#define PERSIST_MAX_AGE_S 300

/* ---- ISR shared data (DRAM) ---- */
static DRAM_ATTR pulse_counter_t s_pc;
static DRAM_ATTR deb_ch_t s_tamper;
static DRAM_ATTR volatile uint32_t s_ms;
static DRAM_ATTR volatile uint8_t s_tamper_level;
static DRAM_ATTR uint8_t s_pulse_active_level;  /* raw GPIO level meaning "active" */
static DRAM_ATTR uint8_t s_tamper_active_level;
static DRAM_ATTR int s_pulse_gpio = CONFIG_APP_PULSE_GPIO;
static DRAM_ATTR int s_tamper_gpio = CONFIG_APP_TAMPER_GPIO;
static DRAM_ATTR TaskHandle_t s_task;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

/* ---- task-side state (only touched by water_task, or under the meter_state lock) ---- */
static int64_t s_base_l;            /* index = base + accepted * lpp (base may be < 0) */
static uint16_t s_lpp = 1;
static leak_det_t s_leak;
static bool s_tamper_enabled;
static volatile bool s_ack_request;

static bool IRAM_ATTR on_tick(gptimer_handle_t t, const gptimer_alarm_event_data_t *e, void *ctx)
{
    (void)t; (void)e; (void)ctx;
    BaseType_t woken = pdFALSE;
    portENTER_CRITICAL_ISR(&s_mux);
    uint32_t now = ++s_ms;
    bool raw = gpio_ll_get_level(&GPIO, (uint32_t)s_pulse_gpio) == s_pulse_active_level;
    int r = pulse_step(&s_pc, raw, now);
    int tr = DEB_NONE;
    if (s_tamper_gpio >= 0) {
        bool traw = gpio_ll_get_level(&GPIO, (uint32_t)s_tamper_gpio) == s_tamper_active_level;
        tr = deb_step(&s_tamper, traw);
        if (tr != DEB_NONE) s_tamper_level = s_tamper.level;
    }
    portEXIT_CRITICAL_ISR(&s_mux);
    if ((r != PULSE_NONE || tr != DEB_NONE) && s_task) {
        vTaskNotifyGiveFromISR(s_task, &woken);
    }
    return woken == pdTRUE;
}

static void apply_config(const app_config_t *c)
{
    meter_state_t *st = meter_state_lock();
    portENTER_CRITICAL(&s_mux);
    s_pc.deb.th_active = c->pulse_min_low_ms ? c->pulse_min_low_ms : 1;
    s_pc.deb.th_idle = c->pulse_min_high_ms ? c->pulse_min_high_ms : 1;
    s_pc.min_interval_ms = c->pulse_max_rate_x10 ? 10000u / c->pulse_max_rate_x10 : 0;
    s_pulse_active_level = c->pulse_active_low ? 0 : 1;
    s_tamper_active_level = c->tamper_active_low ? 0 : 1;
    uint32_t accepted = s_pc.accepted;
    portEXIT_CRITICAL(&s_mux);

    /* keep the index continuous if litres-per-pulse changes */
    uint16_t lpp = c->liters_per_pulse ? c->liters_per_pulse : 1;
    int64_t idx = s_base_l + (int64_t)accepted * s_lpp;
    s_lpp = lpp;
    s_base_l = idx - (int64_t)accepted * lpp;

    s_leak.continuous_min = c->leak_continuous_min;
    s_leak.night_start_h = c->leak_night_start_h;
    s_leak.night_end_h = c->leak_night_end_h;
    s_leak.night_max_l = c->leak_night_max_l;
    s_leak.absence = c->absence_mode;
    /* the temperature sensor may use the same pin: its traffic is not an alarm */
    s_tamper_enabled = c->tamper_enabled && s_tamper_gpio >= 0 &&
                       !(c->temp_enabled && CONFIG_APP_TEMP_GPIO == CONFIG_APP_TAMPER_GPIO);
    if (!s_tamper_enabled && st->tamper) {
        st->tamper = false;
        st->alarm_seq++;
    }
    meter_state_unlock();
}

static void hw_init(void)
{
    app_config_t cfg;
    app_config_get(&cfg);
    pulse_init(&s_pc, cfg.pulse_min_low_ms, cfg.pulse_min_high_ms, cfg.pulse_max_rate_x10);
    deb_init(&s_tamper, 200, 200, false);   /* tamper: slow, 200 ms */

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << s_pulse_gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,   /* weak; use an external 2.2k-10k pull-up */
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (s_tamper_gpio >= 0) io.pin_bit_mask |= 1ULL << s_tamper_gpio;
    ESP_ERROR_CHECK(gpio_config(&io));

    apply_config(&cfg);
    app_config_add_listener(apply_config);

    gptimer_handle_t tmr;
    const gptimer_config_t tc = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000,
        .intr_priority = 3,                 /* above normal level-1 interrupts */
    };
    ESP_ERROR_CHECK(gptimer_new_timer(&tc, &tmr));
    const gptimer_alarm_config_t ac = {
        .alarm_count = 1000,                /* 1 ms */
        .reload_count = 0,
        .flags.auto_reload_on_alarm = true,
    };
    ESP_ERROR_CHECK(gptimer_set_alarm_action(tmr, &ac));
    const gptimer_event_callbacks_t cbs = {.on_alarm = on_tick};
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(tmr, &cbs, NULL));
    ESP_ERROR_CHECK(gptimer_enable(tmr));
    ESP_ERROR_CHECK(gptimer_start(tmr));
    ESP_LOGI(TAG, "pulse input GPIO%d, tamper GPIO%d, sampling 1 kHz on core %d",
             s_pulse_gpio, s_tamper_gpio, xPortGetCoreID());
}

static int local_hour(void)
{
    time_t now = time(NULL);
    if (now < 1700000000) return -1;        /* clock not set yet */
    struct tm tm;
    localtime_r(&now, &tm);
    return tm.tm_hour;
}

static void water_task(void *arg)
{
    (void)arg;
    s_task = xTaskGetCurrentTaskHandle();
    hw_init();
    uint32_t seen = 0;
    int64_t last_pulse_us = 0;
    esp_task_wdt_add(NULL);

    for (;;) {
        esp_task_wdt_reset();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));

        portENTER_CRITICAL(&s_mux);
        uint32_t accepted = s_pc.accepted;
        uint32_t rejected = s_pc.rejected;
        uint32_t last_ms = s_pc.last_accept_ms;
        uint32_t interval = s_pc.last_interval_ms;
        bool has = s_pc.has_last;
        uint32_t now_ms = s_ms;
        bool tamper = s_tamper_level;
        portEXIT_CRITICAL(&s_mux);

        uint32_t newp = accepted - seen;
        seen = accepted;
        int64_t now_us = esp_timer_get_time();
        if (newp) last_pulse_us = now_us - (int64_t)(now_ms - last_ms) * 1000;

        meter_state_t *st = meter_state_lock();
        uint8_t prev_leak = s_leak.active;
        if (s_ack_request) {
            s_ack_request = false;
            leak_ack(&s_leak);
        }
        if (newp) leak_on_pulse(&s_leak, newp * s_lpp);
        float flow = flow_lpm(last_ms, interval, now_ms, has, s_lpp);
        leak_tick(&s_leak, (uint32_t)(now_us / 1000000), flow > 0.0f, local_hour());

        st->water_index_l = (uint64_t)(s_base_l + (int64_t)accepted * s_lpp);
        st->pulses_boot = accepted;
        st->pulses_rejected = rejected;
        st->flow_lpm = flow;
        st->last_pulse_us = last_pulse_us;
        st->leak = s_leak.active;
        bool tamp = s_tamper_enabled && tamper;
        if (s_leak.active != prev_leak || tamp != st->tamper) st->alarm_seq++;
        st->tamper = tamp;
        meter_state_unlock();

        if (s_leak.active & ~prev_leak) ESP_LOGW(TAG, "leak alarm 0x%02x", s_leak.active);
    }
}

/* ---------------- persistence (core 0) ---------------- */
static uint64_t s_saved_l;
static int64_t s_dirty_since_us;
static SemaphoreHandle_t s_save_lock;

esp_err_t water_meter_save_now(void)
{
    meter_state_t st;
    meter_state_get(&st);
    xSemaphoreTake(s_save_lock, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    if (st.water_index_l != s_saved_l) {
        err = water_store_save(st.water_index_l);
        if (err == ESP_OK) s_saved_l = st.water_index_l;
    }
    s_dirty_since_us = 0;
    xSemaphoreGive(s_save_lock);
    return err;
}

static void persist_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        meter_state_t st;
        meter_state_get(&st);
        if (st.water_index_l == s_saved_l) continue;
        int64_t now = esp_timer_get_time();
        if (!s_dirty_since_us) s_dirty_since_us = now;
        uint64_t diff = st.water_index_l > s_saved_l ? st.water_index_l - s_saved_l : s_saved_l - st.water_index_l;
        if (diff >= PERSIST_EVERY_L || now - s_dirty_since_us > (int64_t)PERSIST_MAX_AGE_S * 1000000) {
            if (water_meter_save_now() != ESP_OK) ESP_LOGE(TAG, "saving index failed");
        }
    }
}

esp_err_t water_meter_set_index(uint64_t new_l)
{
    meter_state_t *st = meter_state_lock();
    portENTER_CRITICAL(&s_mux);
    uint32_t accepted = s_pc.accepted;
    portEXIT_CRITICAL(&s_mux);
    uint64_t old = (uint64_t)(s_base_l + (int64_t)accepted * s_lpp);
    s_base_l = (int64_t)new_l - (int64_t)accepted * s_lpp;
    st->water_index_l = new_l;
    meter_state_unlock();
    ESP_LOGI(TAG, "index corrected: %llu L -> %llu L", (unsigned long long)old, (unsigned long long)new_l);
    water_store_log_correction(old, new_l);
    return water_meter_save_now();
}

void water_meter_ack_leak(void)
{
    s_ack_request = true;
    if (s_task) xTaskNotifyGive(s_task);
}

esp_err_t water_meter_start(void)
{
    s_save_lock = xSemaphoreCreateMutex();
    uint64_t idx = 0;
    if (water_store_load(&idx) != ESP_OK) {
        ESP_LOGW(TAG, "no stored index, starting at 0 - set it from the admin page");
        idx = 0;
    } else {
        ESP_LOGI(TAG, "stored index %llu L", (unsigned long long)idx);
    }
    s_base_l = (int64_t)idx;
    s_saved_l = idx;
    meter_state_t *st = meter_state_lock();
    st->water_index_l = idx;
    meter_state_unlock();

    if (xTaskCreatePinnedToCore(water_task, "water_task", 4096, NULL, WATER_TASK_PRIO, NULL, METERING_CORE) != pdPASS)
        return ESP_ERR_NO_MEM;
    if (xTaskCreatePinnedToCore(persist_task, "persist", 3072, NULL, PERSIST_TASK_PRIO, NULL, 0) != pdPASS)
        return ESP_ERR_NO_MEM;
    return ESP_OK;
}
