#pragma once
/*
 * microSD archive (onboard TF slot, SDMMC 4-bit, FAT32).
 *
 * The flash rings stay the reference; the card is a complete, human-readable
 * archive of all three resolutions, filled in the background from the rings:
 *
 *   /HIST/MIN/AAAA/MM/JJ.CSV    one file per day, one line per minute
 *   /HIST/HEURE/AAAA/MM.CSV     one file per month, one line per hour
 *   /HIST/JOUR/AAAA.CSV         one file per year, one line per day
 *
 * Corruption safety:
 *   - every line ends with a CRC32 column; bad or truncated lines are ignored
 *   - files are opened, appended, fsync'ed and closed for each batch
 *   - progress markers (MRK_A / MRK_B, sequence + CRC) are written alternately,
 *     so a power cut never loses both; a fresh / reformatted card is refilled
 *     from the flash rings automatically
 *   - any write error unmounts the card; detection is retried every 5 min
 */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "history.h"

typedef enum {
    SD_ABSENT = 0,      /* no card answered */
    SD_NO_FS,           /* card present, no FAT filesystem (e.g. exFAT): format it */
    SD_MOUNTED,
    SD_ERROR,           /* mounted but a write failed / read-only */
} sd_state_t;

typedef struct {
    sd_state_t state;
    uint64_t total_bytes, free_bytes;
    bool write_ok;
    uint32_t exported_ts[HIST_RING_COUNT];  /* last record copied to the card */
    uint32_t pending[HIST_RING_COUNT];      /* records still to copy (approx.) */
    bool busy;                              /* formatting / catching up */
} sd_status_t;

void history_sd_init(void);
bool history_sd_mounted(void);
void history_sd_status(sd_status_t *st);

/* Called every second by the history task: retry detection, copy new records. */
void history_sd_tick(bool enabled);

/* Reads archived records with from <= ts < to, oldest first; when more than
 * max exist, the newest max are kept. Returns the count. */
int history_sd_query(hist_res_t res, uint32_t from, uint32_t to, hist_rec_t *out, int max);

/* Formats the card as FAT32 (erases everything on it) and remounts it. */
esp_err_t history_sd_format(void);
/* Unmounts (if needed) and tries to detect the card again. */
esp_err_t history_sd_remount(void);
