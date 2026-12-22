/*
 * Linky + water meter firmware for the Waveshare ESP32-P4-ETH and ESP32-S3-ETH.
 *
 *   core 1 : tic_task (UART1, TIC historique), water_task + 1 kHz IRAM sampling ISR
 *   core 0 : Ethernet/lwIP, HTTP server + WebSocket, MQTT, history, persistence, LED
 */
#include <stdio.h>
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "app_config.h"
#include "meter_state.h"
#include "water_store.h"
#include "metering.h"
#include "net_eth.h"
#include "history.h"
#include "web_server.h"
#include "mqtt_pub.h"
#include "status_led.h"

static const char *TAG = "main";

static void init_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "erasing NVS (%s)", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

/* BOOT button held 10 s: reset settings and admin password. The water index is kept. */
#if CONFIG_IDF_TARGET_ESP32S3
/* S3: BOOT (GPIO0) held at power-on starts the ROM loader instead of this firmware,
 * so it is watched during the first minute after startup. */
static void reset_button_task(void *arg)
{
    const int pin = CONFIG_APP_RESET_BUTTON_GPIO;
    int held = 0;
    for (int i = 0; i < 600 || held; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
        held = gpio_get_level(pin) == 0 ? held + 1 : 0;
        if (held == 5) ESP_LOGW(TAG, "BOOT button pressed: keep it pressed 10 s for a factory reset");
        if (held == 100) {
            ESP_LOGW(TAG, "FACTORY RESET (settings + password; water index kept)");
            water_meter_save_now();
            app_config_factory_reset();
            esp_restart();
        }
    }
    vTaskDelete(NULL);
}

static void check_factory_reset(void)
{
    const int pin = CONFIG_APP_RESET_BUTTON_GPIO;
    if (pin < 0) return;
    gpio_config_t io = {.pin_bit_mask = 1ULL << pin, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&io);
    xTaskCreatePinnedToCore(reset_button_task, "reset_btn", 4096, NULL, 1, NULL, 0);
}
#else
/* P4: read at power-on, before Ethernet init (the BOOT pin, GPIO35, is also RMII TXD1). */
static void check_factory_reset(void)
{
    const int pin = CONFIG_APP_RESET_BUTTON_GPIO;
    if (pin < 0) return;
    gpio_config_t io = {.pin_bit_mask = 1ULL << pin, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&io);
    vTaskDelay(pdMS_TO_TICKS(20));
    if (gpio_get_level(pin) != 0) {
        gpio_reset_pin(pin);
        return;
    }
    ESP_LOGW(TAG, "BOOT button pressed: keep it pressed 10 s for a factory reset");
    for (int i = 0; i < 100; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (gpio_get_level(pin) != 0) {
            ESP_LOGI(TAG, "released, no reset");
            gpio_reset_pin(pin);
            return;
        }
    }
    ESP_LOGW(TAG, "FACTORY RESET (settings + password; water index kept)");
    app_config_factory_reset();
    gpio_reset_pin(pin);
}
#endif

void app_main(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    ESP_LOGI(TAG, "ESPhome %s (IDF %s)", app->version, app->idf_ver);

    init_nvs();
    check_factory_reset();
    ESP_ERROR_CHECK(app_config_init());
    meter_state_init();
    ESP_ERROR_CHECK(water_store_init());

    /* metering first: core 1, independent of the network */
    ESP_ERROR_CHECK(water_meter_start());
    ESP_ERROR_CHECK(tic_reader_start());

    /* core 0 services */
    ESP_ERROR_CHECK(net_eth_start());
    if (history_start() != ESP_OK) ESP_LOGE(TAG, "history disabled");
    ESP_ERROR_CHECK(web_server_start());
    ESP_ERROR_CHECK(mqtt_pub_start());
    status_led_start();
    if (temp_sensor_start() != ESP_OK) ESP_LOGE(TAG, "temperature sensor task not started");

    /* OTA: if this image is new, confirm it after 30 s of healthy running;
     * a crash before that makes the bootloader roll back. */
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK &&
        st == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGI(TAG, "new firmware: validating in 30 s");
        vTaskDelay(pdMS_TO_TICKS(30000));
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "firmware marked valid");
    }
}
