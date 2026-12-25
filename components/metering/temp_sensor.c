/*
 * Pipe temperature: one DS18B20 on a 1-Wire bus (RMT driver), read every 10 s.
 * Runs on core 0 at low priority: it never disturbs the metering core.
 *
 * By default it shares GPIO23 with the water meter alarm input: enabling the sensor
 * disables that input (see water_meter.c).
 */
#include "metering.h"
#include "meter_state.h"
#include "app_config.h"
#include "temp_logic.h"
#include "onewire_bus.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "temp";

#define PERIOD_MS    10000
#define CONVERT_MS   800            /* 12 bits: 750 ms max */
#define STALE_US     (60LL * 1000000)    /* value no longer shown */
#define LOST_US      (180LL * 1000000)   /* "sensor silent" alarm */

#define CMD_SKIP_ROM 0xCC           /* only one sensor on the bus */
#define CMD_CONVERT  0x44
#define CMD_READ     0xBE

static TaskHandle_t s_task;

static onewire_bus_handle_t bus_open(void)
{
    onewire_bus_handle_t bus = NULL;
    onewire_bus_config_t bc = {.bus_gpio_num = CONFIG_APP_TEMP_GPIO, .flags.en_pull_up = true};
    onewire_bus_rmt_config_t rc = {.max_rx_bytes = 10};
    esp_err_t err = onewire_new_bus_rmt(&bc, &rc, &bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "1-Wire init failed: %s", esp_err_to_name(err));
        return NULL;
    }
    ESP_LOGI(TAG, "DS18B20 on GPIO%d", CONFIG_APP_TEMP_GPIO);
    return bus;
}

static void bus_close(onewire_bus_handle_t bus)
{
    onewire_bus_del(bus);
    gpio_reset_pin(CONFIG_APP_TEMP_GPIO);          /* back to an input with pull-up (meter alarm) */
    gpio_set_direction(CONFIG_APP_TEMP_GPIO, GPIO_MODE_INPUT);
}

static bool read_once(onewire_bus_handle_t bus, float *t)
{
    const uint8_t conv[] = {CMD_SKIP_ROM, CMD_CONVERT}, rd[] = {CMD_SKIP_ROM, CMD_READ};
    uint8_t sp[9];
    if (onewire_bus_reset(bus) != ESP_OK) return false;            /* nobody answers */
    if (onewire_bus_write_bytes(bus, conv, sizeof conv) != ESP_OK) return false;
    vTaskDelay(pdMS_TO_TICKS(CONVERT_MS));
    if (onewire_bus_reset(bus) != ESP_OK) return false;
    if (onewire_bus_write_bytes(bus, rd, sizeof rd) != ESP_OK) return false;
    if (onewire_bus_read_bytes(bus, sp, sizeof sp) != ESP_OK) return false;
    return ds18b20_decode(sp, t);
}

static void set_disabled(void)
{
    meter_state_t *st = meter_state_lock();
    if (st->frost || st->temp_lost) st->alarm_seq++;
    st->temp_enabled = st->temp_ok = st->temp_lost = false;
    st->frost = FROST_NONE;
    meter_state_unlock();
}

static void temp_task(void *arg)
{
    (void)arg;
    onewire_bus_handle_t bus = NULL;
    int64_t last_ok = 0;
    vTaskDelay(pdMS_TO_TICKS(2000));               /* after the GPIO setup of water_task */
    for (;;) {
        app_config_t c;
        app_config_get(&c);
        if (!c.temp_enabled) {
            if (bus) { bus_close(bus); bus = NULL; }
            set_disabled();
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        if (!bus) {
            bus = bus_open();
            last_ok = esp_timer_get_time();        /* grace period before "lost" */
        }
        float t = 0;
        bool ok = false;
        for (int i = 0; bus && i < 3 && !ok; i++) ok = read_once(bus, &t);
        int64_t now = esp_timer_get_time();
        if (ok) last_ok = now;

        meter_state_t *st = meter_state_lock();
        int frost = st->frost;
        bool lost = now - last_ok > LOST_US;
        st->temp_enabled = true;
        if (ok) {
            st->temp_c = t;
            st->temp_ok = true;
            frost = frost_step(frost, t, c.frost_warn_x10, c.frost_alarm_x10);
        } else {
            st->temp_errors++;
            if (now - last_ok > STALE_US) st->temp_ok = false;
            if (lost) frost = FROST_NONE;          /* replaced by the "sensor silent" alarm */
        }
        bool changed = frost != st->frost || lost != st->temp_lost;
        if (changed) st->alarm_seq++;
        st->frost = (uint8_t)frost;
        st->temp_lost = lost;
        meter_state_unlock();
        if (changed) ESP_LOGW(TAG, "%.1f C, frost level %d%s", (double)t, frost, lost ? ", sensor silent" : "");

        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(PERIOD_MS));
    }
}

static void on_config(const app_config_t *c)
{
    (void)c;
    if (s_task) xTaskNotifyGive(s_task);
}

esp_err_t temp_sensor_start(void)
{
    if (CONFIG_APP_TEMP_GPIO < 0) return ESP_OK;
    app_config_add_listener(on_config);
    return xTaskCreatePinnedToCore(temp_task, "temp", 4096, NULL, 2, &s_task, 0) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
