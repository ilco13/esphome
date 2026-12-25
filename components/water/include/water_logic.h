#pragma once
/*
 * Water pulse logic - pure C, no ESP-IDF dependency (unit-tested on the host).
 *
 *  - deb_*   : integrator debounce, one step per millisecond (called from an IRAM ISR)
 *  - pulse_* : debounce + max-rate rejection -> accepted / rejected pulse counters
 *  - flow_*  : flow rate in L/min from the interval between pulses
 *  - leak_*  : leak detection rules (continuous flow, night consumption, absence)
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define WATER_IRAM IRAM_ATTR
#else
#define WATER_IRAM
#endif

/* ---------- debounce ---------- */
typedef struct {
    uint8_t level;          /* debounced: 1 = active, 0 = idle */
    uint16_t integ;         /* integrator */
    uint16_t th_active;     /* ms the input must (mostly) stay active before accepting */
    uint16_t th_idle;       /* ms the input must (mostly) stay idle before accepting */
} deb_ch_t;

enum { DEB_NONE = 0, DEB_TO_ACTIVE = 1, DEB_TO_IDLE = -1 };

void deb_init(deb_ch_t *d, uint16_t th_active_ms, uint16_t th_idle_ms, bool initial_active);
int deb_step(deb_ch_t *d, bool raw_active);

/* ---------- pulse counter ---------- */
typedef struct {
    deb_ch_t deb;
    uint32_t min_interval_ms;   /* derived from max rate */
    uint32_t last_accept_ms;
    uint32_t last_interval_ms;  /* interval between the last 2 accepted pulses, 0 = unknown */
    bool has_last;
    volatile uint32_t accepted;
    volatile uint32_t rejected;
} pulse_counter_t;

enum { PULSE_NONE = 0, PULSE_ACCEPTED, PULSE_REJECTED };

void pulse_init(pulse_counter_t *p, uint16_t min_active_ms, uint16_t min_idle_ms, uint16_t max_rate_x10);
int pulse_step(pulse_counter_t *p, bool raw_active, uint32_t now_ms);

/* ---------- flow ---------- */
/* liters_per_pulse * 60000 / interval, decays when no pulse comes, 0 after 60 s */
float flow_lpm(uint32_t last_pulse_ms, uint32_t last_interval_ms, uint32_t now_ms,
               bool has_pulse, uint16_t liters_per_pulse);

/* ---------- leak detection ---------- */
enum {
    LEAK_CONTINUOUS = 1 << 0,
    LEAK_NIGHT      = 1 << 1,
    LEAK_ABSENCE    = 1 << 2,
};

typedef struct {
    /* configuration */
    uint16_t continuous_min;    /* 0 = disabled */
    uint8_t night_start_h, night_end_h;
    uint16_t night_max_l;       /* 0 = disabled */
    bool absence;
    /* state */
    bool flowing;
    uint32_t flow_start_s;
    bool in_night;
    uint32_t night_liters;
    uint8_t active;             /* LEAK_* bitmask, latched until leak_ack() */
} leak_det_t;

void leak_init(leak_det_t *l);
void leak_on_pulse(leak_det_t *l, uint32_t liters);
/* Call about once per second. local_hour = -1 when the clock is not set yet. */
void leak_tick(leak_det_t *l, uint32_t now_s, bool flowing, int local_hour);
void leak_ack(leak_det_t *l);
bool hour_in_window(int hour, uint8_t start, uint8_t end);

/* Manual correction of the index, as kept in the log. */
typedef struct {
    int64_t ts;          /* unix time (0 if the clock was not set) */
    uint64_t old_l;
    uint64_t new_l;
} water_correction_t;
/* Litres added to the index by the corrections made at or after `since`. */
int64_t water_corrections_since(const water_correction_t *log, int n, int64_t since);

#ifdef __cplusplus
}
#endif
