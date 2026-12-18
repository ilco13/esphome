#pragma once
/*
 * History: three append-only rings in the raw "history" flash partition
 * (minute, hour, day). Each record is 64 bytes, holds the bucket deltas and
 * the absolute indexes at the end of the bucket, a sequence number and a CRC.
 * Power-loss safe: a torn record fails its CRC and is ignored at boot.
 *
 *   ring     size   capacity
 *   minute   8 MB   131072 records  ~ 91 days
 *   hour     4 MB    65536 records  ~ 7.5 years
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
    uint8_t reserved[8];
    uint32_t crc;           /* CRC32 of the preceding 60 bytes */
} hist_rec_t;

_Static_assert(sizeof(hist_rec_t) == 64, "record must be 64 bytes");

#define HIST_F_LINKY 0x0001   /* Linky data valid for the whole bucket */
#define HIST_F_WATER 0x0002

typedef struct {
    uint64_t wh, wh_offpeak, water_l;
} hist_totals_t;

esp_err_t history_start(void);

/* Reads records with from <= ts < to, oldest first, at most max. Returns count. */
int history_query(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max);

/* Totals for the current day / month / year (including the running buckets). */
void history_get_totals(hist_totals_t *today, hist_totals_t *month, hist_totals_t *year);

bool history_sd_present(void);

/* Ring statistics for diagnostics */
void history_ring_info(hist_res_t res, uint32_t *count, uint32_t *capacity);

#ifdef __cplusplus
}
#endif
