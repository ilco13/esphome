/*
 * Linky TIC reader: UART1, 1200 bd 7E1 (mode historique).
 * Runs on core 1. The UART driver ISR is in IRAM (CONFIG_UART_ISR_IN_IRAM)
 * and the RX FIFO + 2 KB ring buffer hold ~17 s of TIC data, so flash
 * operations on core 0 cannot make us lose bytes.
 */
#include <string.h>
#include "metering.h"
#include "meter_state.h"
#include "app_config.h"
#include "tic_parser.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "tic";

#define TIC_UART      UART_NUM_1
#define TIC_RX_BUF    2048
#define TIC_TASK_PRIO 20

static QueueHandle_t s_uart_queue;
static tic_parser_t s_parser;
static volatile uint16_t s_timeout_s = 10;

static void on_frame(const tic_data_t *d, bool clean, void *ctx)
{
    (void)ctx;
    (void)clean;
    meter_state_t *st = meter_state_lock();
    st->tic = *d;
    st->tic_stats = s_parser.stats;
    st->tic_valid = true;
    st->tic_last_us = esp_timer_get_time();
    if (st->tic_lost) {
        st->tic_lost = false;
        st->alarm_seq++;
    }
    meter_state_unlock();
}

static void apply_config(const app_config_t *c)
{
    uart_set_line_inverse(TIC_UART, c->tic_inverted ? UART_SIGNAL_RXD_INV : UART_SIGNAL_INV_DISABLE);
    s_timeout_s = c->tic_timeout_s;
}

static void tic_hw_init(void);

static void tic_task(void *arg)
{
    (void)arg;
    uint8_t buf[128];
    uart_event_t ev;
    tic_hw_init();
    int64_t boot_us = esp_timer_get_time();

    for (;;) {
        if (xQueueReceive(s_uart_queue, &ev, pdMS_TO_TICKS(1000))) {
            switch (ev.type) {
            case UART_DATA: {
                size_t avail = ev.size;
                while (avail > 0) {
                    int n = uart_read_bytes(TIC_UART, buf, avail > sizeof buf ? sizeof buf : avail, 0);
                    if (n <= 0) break;
                    tic_parser_feed(&s_parser, buf, (size_t)n);
                    avail -= (size_t)n;
                }
                break;
            }
            case UART_FIFO_OVF:
            case UART_BUFFER_FULL:
                ESP_LOGW(TAG, "rx overflow, flushing");
                uart_flush_input(TIC_UART);
                xQueueReset(s_uart_queue);
                break;
            case UART_PARITY_ERR:
            case UART_FRAME_ERR:
                /* the corrupted byte makes the group checksum fail: nothing to do */
                break;
            default:
                break;
            }
        }

        /* "Linky lost" supervision */
        int64_t now = esp_timer_get_time();
        meter_state_t *st = meter_state_lock();
        int64_t ref = st->tic_valid ? st->tic_last_us : boot_us;
        bool lost = (now - ref) > (int64_t)s_timeout_s * 1000000;
        if (lost != st->tic_lost) {
            st->tic_lost = lost;
            st->alarm_seq++;
            if (lost) ESP_LOGW(TAG, "no valid TIC frame for %u s", s_timeout_s);
        }
        st->tic_stats = s_parser.stats;
        meter_state_unlock();
    }
}

/* Driver init is done from the core-1 task so that the UART interrupt is
 * allocated on core 1 (interrupts are bound to the core that installs them). */
static void tic_hw_init(void)
{
    app_config_t cfg;
    app_config_get(&cfg);
    const uart_config_t uc = {
        .baud_rate = 1200,
        .data_bits = UART_DATA_7_BITS,
        .parity = UART_PARITY_EVEN,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(TIC_UART, TIC_RX_BUF, 0, 32, &s_uart_queue, 0));
    ESP_ERROR_CHECK(uart_param_config(TIC_UART, &uc));
    ESP_ERROR_CHECK(uart_set_pin(TIC_UART, UART_PIN_NO_CHANGE, CONFIG_APP_TIC_RX_GPIO,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    uart_set_rx_timeout(TIC_UART, 3);           /* symbols: deliver data quickly */
    apply_config(&cfg);
    app_config_add_listener(apply_config);
    ESP_LOGI(TAG, "TIC reader on GPIO%d, 1200 7E1, core %d", CONFIG_APP_TIC_RX_GPIO, xPortGetCoreID());
}

esp_err_t tic_reader_start(void)
{
    tic_parser_init(&s_parser, on_frame, NULL);
    BaseType_t ok = xTaskCreatePinnedToCore(tic_task, "tic_task", 4096, NULL, TIC_TASK_PRIO, NULL, METERING_CORE);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
