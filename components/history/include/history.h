#pragma once
/*
 * History: three append-only rings in the raw "history" flash partition
 * (minute, hour, day). Each record is 64 bytes, holds the bucket deltas and
 * the absolute indexes at the end of the bucket, a sequence number and a CRC.
 * Power-loss safe: a torn record fails its CRC and is ignored at boot.
 *
 *   ring     size   capacity
 *   minute   8 MB   131072 records  ~ 91 days
 *   hour     7 MB   114688 records  ~ 13 years
 *   day      1 MB    16384 records  ~ 45 years
 *
 * Runs on core 0 (history_task). Optional CSV export to the microSD card.
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { HIST_MIN = 0, HIST_HOUR, HIST_DAY, HIST_RING_COUNT } hist_res_t;

typedef struct __attribute__((packed)) {
    uint32_t seq;           /* 0xFFFFFFFF = erased */
    uint32_t ts;            /* bucket start, unix time UTC */
    uint32_t wh;            /* Linky energy in the bucket, Wh */
    uint32_t wh_offpeak;    /* part in off-peak periods (HC / HN / BBRHC*) */
    uint32_t water_l;       /* water in the bucket, litres */
    uint16_t papp_avg;      /* VA */
    uint16_t papp_max;      /* VA */
    uint64_t linky_total_wh;/* absolute index at bucket end (0 = unknown) */
    uint64_t water_index_l; /* absolute index at bucket end */
    uint16_t flags;         /* HIST_F_* */
    uint16_t iinst_max;     /* A */
    uint64_t offpeak_total_wh; /* absolute off-peak index at bucket end */
    uint16_t tempo_daw[3];  /* Tempo: energy per colour in the bucket, deca-Wh (bleu, blanc, rouge) */
    uint8_t tariff;         /* TARIFF_* at the end of the bucket */
    uint8_t temp_min;       /* lowest pipe temperature, temp_pack() format (0 = none) */
    uint32_t crc;           /* CRC32 of the preceding 60 bytes */
} hist_rec_t;

_Static_assert(sizeof(hist_rec_t) == 64, "record must be 64 bytes");

enum { TARIFF_UNKNOWN = 0, TARIFF_BASE, TARIFF_HCHP, TARIFF_EJP, TARIFF_TEMPO };

#define HIST_F_LINKY 0x0001   /* Linky data valid for the whole bucket */
#define HIST_F_WATER 0x0002

typedef struct {
    uint64_t wh, wh_offpeak, water_l;
    uint64_t tempo_wh[3];   /* bleu, blanc, rouge */
} hist_totals_t;

esp_err_t history_start(void);

/* Reads records with from <= ts < to, oldest first, at most max. Returns count. */
int history_query(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max);

/* Same as history_query, but completes with the microSD archive for the part
 * of the period that is older than what the flash rings still hold. */
int history_query_all(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max);

/* Reads records with ts >= from, oldest first, at most max (for exports). */
int history_query_forward(hist_res_t res, uint32_t from, hist_rec_t *out, int max);

/* ---- aberrant values: detection and user-approved corrections ----
 * A correction removes `amount` (Wh or L) from every record whose interval
 * contains [t0, t1): the bad minute, and the hour / day / month around it.
 * Corrections are stored in NVS and applied when reading (history_query*),
 * the flash rings themselves are never rewritten. */
typedef enum { HFIX_ELEC = 1, HFIX_WATER = 2 } hfix_kind_t;

typedef struct {
    uint32_t t0, t1;
    uint8_t kind;           /* hfix_kind_t */
    uint8_t ignored;        /* 1: user said "this value is right", don't propose again */
    uint8_t res;            /* resolution where it was detected */
    uint8_t pad;
    uint32_t amount;        /* Wh or L removed */
} hist_fix_t;

typedef struct {
    uint32_t t0, t1;
    uint8_t kind, res;
    uint32_t value;         /* recorded value, Wh or L */
    uint32_t proposed;      /* plausible replacement (median of the neighbours) */
    uint32_t limit;         /* physical maximum for that interval */
} hist_anomaly_t;

typedef struct {
    uint32_t ts;
    uint64_t from_wh, to_wh;
} hist_linky_event_t;

#define HFIX_MAX 64
#define HFIX_EVT_MAX 8

/* Scans the flash history (a few hundred ms); results are cached. */
int history_anomalies_scan(void);
/* Last scan results; returns the count (also when out is NULL). */
int history_anomalies(hist_anomaly_t *out, int max);
int history_fixes(hist_fix_t *out, int max);
esp_err_t history_fix_add(uint32_t t0, uint32_t t1, uint8_t kind, uint8_t res, uint32_t amount, bool ignore);
esp_err_t history_fix_remove(uint32_t t0, uint8_t kind);
int history_linky_events(hist_linky_event_t *out, int max);
esp_err_t history_linky_events_clear(void);

/* Totals for the current day / month / year (including the running buckets). */
void history_get_totals(hist_totals_t *today, hist_totals_t *month, hist_totals_t *year);

bool history_sd_present(void);

/* Ring statistics for diagnostics */
void history_ring_info(hist_res_t res, uint32_t *count, uint32_t *capacity);

#ifdef __cplusplus
}
#endif
