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
    uint32_t tic_idx_rejected;  /* frames whose indexes were implausible (kept the previous ones) */
    uint32_t tic_rebase_seq;
    bool tic_standard;          /* reader currently in mode standard (9600 bd) */    /* bumped when a new index baseline is accepted (meter change...) */

    /* ---- water ---- */
    uint64_t water_index_l;     /* meter index, litres */
    uint32_t pulses_boot;       /* accepted pulses since boot */
    uint32_t pulses_rejected;   /* rejected (too fast) since boot */
    float flow_lpm;
    int64_t last_pulse_us;
    uint8_t leak;               /* LEAK_* bitmask (latched) */
    bool tamper;

    /* ---- pipe temperature (optional DS18B20) ---- */
    bool temp_enabled;
    bool temp_ok;               /* temp_c is recent */
    bool temp_lost;             /* enabled, but silent for 3 min */
    uint8_t frost;              /* FROST_* */
    float temp_c;
    uint32_t temp_errors;       /* failed readings since boot */

    /* bumped whenever an alarm state changes (leak, tamper, tic_lost, frost, temp_lost) */
    uint32_t alarm_seq;
} meter_state_t;

void meter_state_init(void);
/* Take a consistent copy. */
void meter_state_get(meter_state_t *out);
/* Lock / unlock for writers. Keep the critical section tiny. */
meter_state_t *meter_state_lock(void);
void meter_state_unlock(void);

/* Tempo: per-colour totals (bleu, blanc, rouge) in Wh; false if not a Tempo meter. */
bool meter_tic_tempo_wh(const tic_data_t *d, uint64_t out[3]);
/* Contract from OPTARIF: 0 unknown, 1 base, 2 HC/HP, 3 EJP, 4 Tempo (= TARIFF_*). */
int meter_tic_tariff(const tic_data_t *d);

/* Off-peak (HC/HN/BBRHC*) part of the total index, Wh. */
uint64_t meter_tic_offpeak_wh(const tic_data_t *d);

#ifdef __cplusplus
}
#endif
