#include "status_led.h"
#include "app_config.h"
#include "meter_state.h"
#include "net_eth.h"
#include "led_strip.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "led";
static led_strip_handle_t s_strip;
static volatile uint8_t s_mode;

static void on_config(const app_config_t *c) { s_mode = c->led_mode; }

static void set(uint8_t r, uint8_t g, uint8_t b)
{
    led_strip_set_pixel(s_strip, 0, r, g, b);
    led_strip_refresh(s_strip);
}

static void led_task(void *arg)
{
    (void)arg;
    uint32_t last_frames = 0, last_pulses = 0, tick = 0;
    int pulse_hold = 0, frame_hold = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(50));
        tick++;
        meter_state_t st;
        meter_state_get(&st);
        uint32_t frames = st.tic_stats.frames_ok + st.tic_stats.frames_bad;
        if (frames != last_frames) { last_frames = frames; frame_hold = 1; }
        if (st.pulses_boot != last_pulses) { last_pulses = st.pulses_boot; pulse_hold = 4; }

        bool blink = (tick / 10) % 2;   /* 1 Hz */
        bool pulse = pulse_hold > 0, frame = frame_hold > 0;
        if (pulse_hold > 0) pulse_hold--;
        if (frame_hold > 0) frame_hold--;
        if (s_mode == LED_MODE_OFF) set(0, 0, 0);
        else if (s_mode == LED_MODE_ALL && pulse) set(0, 0, 40);
        else if (st.leak || st.tamper || st.frost >= 2) set(blink ? 60 : 0, 0, 0);
        else if (s_mode == LED_MODE_ALL && frame) set(0, 30, 0);
        else if (st.tic_lost || !net_is_up()) set(blink ? 40 : 0, blink ? 15 : 0, 0);
        else set(0, s_mode == LED_MODE_ALL ? 2 : 0, 0);     /* all good: dim green, or dark */
    }
}

esp_err_t status_led_start(void)
{
    if (CONFIG_APP_LED_GPIO < 0) return ESP_OK;
    led_strip_config_t sc = {
        .strip_gpio_num = CONFIG_APP_LED_GPIO,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    led_strip_rmt_config_t rc = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    esp_err_t err = led_strip_new_rmt_device(&sc, &rc, &s_strip);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "LED init failed: %s", esp_err_to_name(err));
        return err;
    }
    app_config_t cfg;
    app_config_get(&cfg);
    on_config(&cfg);
    app_config_add_listener(on_config);
    xTaskCreatePinnedToCore(led_task, "led", 3072, NULL, 2, NULL, 0);
    return ESP_OK;
}
