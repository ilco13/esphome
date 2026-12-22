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
#include "esp_task_wdt.h"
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
static volatile uint8_t s_mode_cfg = TIC_MODE_AUTO;
static volatile bool s_mode_changed;
static bool s_std;                      /* current mode: standard (9600) or historique (1200) */
static int64_t s_last_frame_us, s_mode_since_us;
#define AUTO_SWITCH_US (12 * 1000000LL)

/* Index plausibility filter (core 1). The 6-bit group checksum lets ~1/64 of
 * corrupted groups through, which can turn "HCHP 012345678" into
 * "HCHP 912345678". A frame whose indexes moved backwards or faster than the
 * subscribed power allows keeps the previous indexes. A new baseline (meter
 * replaced, index reset by Enedis) is accepted once REBASE_FRAMES consecutive
 * frames agree with each other. */
#define BOOT_FRAMES   3
#define REBASE_FRAMES 30

static tic_data_t s_ref, s_cand;
static bool s_ref_ok;
static int64_t s_ref_us, s_cand_us;
static int s_cand_n;

static void on_frame(const tic_data_t *d, bool clean, void *ctx)
{
    (void)ctx;
    (void)clean;
    int64_t now = esp_timer_get_time();
    s_last_frame_us = now;
    bool accept = true, rebase = false;

    if (!s_ref_ok || !tic_indexes_plausible(&s_ref, d, (uint32_t)((now - s_ref_us) / 1000))) {
        if (s_cand_n > 0 && tic_indexes_plausible(&s_cand, d, (uint32_t)((now - s_cand_us) / 1000))) s_cand_n++;
        else s_cand_n = 1;
        s_cand = *d;
        s_cand_us = now;
        int need = s_ref_ok ? REBASE_FRAMES : BOOT_FRAMES;
        if (s_cand_n >= need) {
            rebase = s_ref_ok;
            if (rebase) ESP_LOGW(TAG, "Linky indexes jumped from %llu to %llu Wh: new baseline accepted",
                                 (unsigned long long)tic_total_wh(&s_ref), (unsigned long long)tic_total_wh(d));
            s_cand_n = 0;
        } else {
            accept = false;
        }
    } else {
        s_cand_n = 0;
    }
    if (accept) {
        s_ref = *d;
        s_ref_us = now;
        s_ref_ok = true;
    }

    meter_state_t *st = meter_state_lock();
    st->tic_stats = s_parser.stats;
    if (!accept && !s_ref_ok) {          /* still waiting for a consistent start */
        meter_state_unlock();
        return;
    }
    st->tic = *d;
    if (!accept) {                       /* keep the live values, not the suspicious indexes */
        memcpy(st->tic.index, s_ref.index, sizeof st->tic.index);
        st->tic.index_present = s_ref.index_present;
        st->tic_idx_rejected++;
    }
    if (rebase) st->tic_rebase_seq++;
    st->tic_valid = true;
    st->tic_last_us = now;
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
    if (c->tic_mode != s_mode_cfg) {
        s_mode_cfg = c->tic_mode;
        s_mode_changed = true;          /* applied by tic_task */
    }
}

/* runs in tic_task only */
static void set_mode(bool standard)
{
    s_std = standard;
    uart_set_baudrate(TIC_UART, standard ? 9600 : 1200);
    uart_flush_input(TIC_UART);
    xQueueReset(s_uart_queue);
    tic_parser_set_standard(&s_parser, standard);
    s_ref_ok = false;                   /* the index layout may differ: restart the filter */
    s_cand_n = 0;
    s_mode_since_us = esp_timer_get_time();
    meter_state_t *st = meter_state_lock();
    st->tic_standard = standard;
    meter_state_unlock();
    ESP_LOGI(TAG, "mode %s (%d bd)", standard ? "standard" : "historique", standard ? 9600 : 1200);
}

static void tic_hw_init(void);

static void tic_task(void *arg)
{
    (void)arg;
    uint8_t buf[128];
    uart_event_t ev;
    tic_hw_init();
    int64_t boot_us = esp_timer_get_time();
    esp_task_wdt_add(NULL);

    for (;;) {
        esp_task_wdt_reset();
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

        /* mode selection */
        int64_t now = esp_timer_get_time();
        if (s_mode_changed) {
            s_mode_changed = false;
            set_mode(s_mode_cfg == TIC_MODE_STANDARD);
        } else if (s_mode_cfg == TIC_MODE_AUTO && now - s_mode_since_us > AUTO_SWITCH_US &&
                   (s_last_frame_us < s_mode_since_us || now - s_last_frame_us > AUTO_SWITCH_US)) {
            set_mode(!s_std);           /* nothing decoded at this speed: try the other mode */
        }

        /* "Linky lost" supervision */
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
    s_mode_changed = false;
    set_mode(cfg.tic_mode == TIC_MODE_STANDARD);
    app_config_add_listener(apply_config);
    ESP_LOGI(TAG, "TIC reader on GPIO%d, 1200 7E1, core %d", CONFIG_APP_TIC_RX_GPIO, xPortGetCoreID());
}

esp_err_t tic_reader_start(void)
{
    tic_parser_init(&s_parser, on_frame, NULL);
    BaseType_t ok = xTaskCreatePinnedToCore(tic_task, "tic_task", 4096, NULL, TIC_TASK_PRIO, NULL, METERING_CORE);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
