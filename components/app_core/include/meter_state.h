#pragma once
/*
 * Shared live state, written by the metering tasks (core 1) and read by the
 * network/UI side (core 0). Accesses are short copies under a mutex; core 1
 * never waits on the network or on storage.
 */
#include <stdbool.h>
#include <stdint.h>
#include "tic_parser.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* ---- Linky ---- */
    bool tic_valid;             /* at least one frame received since boot */
    bool tic_lost;              /* no valid frame for > tic_timeout_s */
    int64_t tic_last_us;        /* esp_timer time of the last frame */
    tic_data_t tic;
    tic_stats_t tic_stats;

    /* ---- water ---- */
    uint64_t water_index_l;     /* meter index, litres */
    uint32_t pulses_boot;       /* accepted pulses since boot */
    uint32_t pulses_rejected;   /* rejected (too fast) since boot */
    float flow_lpm;
    int64_t last_pulse_us;
    uint8_t leak;               /* LEAK_* bitmask (latched) */
    bool tamper;

    /* bumped whenever an alarm state changes (leak, tamper, tic_lost) */
    uint32_t alarm_seq;
} meter_state_t;

void meter_state_init(void);
/* Take a consistent copy. */
void meter_state_get(meter_state_t *out);
/* Lock / unlock for writers. Keep the critical section tiny. */
meter_state_t *meter_state_lock(void);
void meter_state_unlock(void);

/* Off-peak (HC/HN/BBRHC*) part of the total index, Wh. */
uint64_t meter_tic_offpeak_wh(const tic_data_t *d);

#ifdef __cplusplus
}
#endif
