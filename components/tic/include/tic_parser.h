#pragma once
/*
 * Linky / CBE "TIC historique" stream parser (1200 bd, 7E1).
 *
 * Pure C, no ESP-IDF dependency: unit-tested on the host (test/host).
 *
 * Frame : STX(0x02) { LF label SP value SP checksum CR } ETX(0x03)
 *         EOT(0x04) aborts the current frame.
 * Checksum (historique, mode 1): (sum of bytes of "label SP value") & 0x3F) + 0x20
 */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    TIC_IDX_BASE = 0,
    TIC_IDX_HCHC,
    TIC_IDX_HCHP,
    TIC_IDX_EJPHN,
    TIC_IDX_EJPHPM,
    TIC_IDX_BBRHCJB,
    TIC_IDX_BBRHPJB,
    TIC_IDX_BBRHCJW,
    TIC_IDX_BBRHPJW,
    TIC_IDX_BBRHCJR,
    TIC_IDX_BBRHPJR,
    TIC_IDX_COUNT
};

extern const char *const tic_index_labels[TIC_IDX_COUNT];

typedef struct {
    char adco[13];          /* meter address */
    char optarif[5];        /* BASE, HC.., EJP., BBRx */
    uint16_t isousc;        /* subscribed current, A */
    uint32_t index[TIC_IDX_COUNT]; /* Wh */
    uint16_t index_present; /* bitmask of TIC_IDX_* seen */
    char ptec[5];           /* current tariff period: TH.., HC.., HP.., HN.., PM.., HCJB.. */
    char demain[5];         /* Tempo: tomorrow colour */
    uint16_t iinst[3];      /* A, phase 1..3 (single phase: [0]) */
    uint16_t imax[3];
    uint16_t adps;          /* overcurrent warning, A (single phase) */
    uint16_t adir[3];       /* overcurrent warning per phase (three phase) */
    uint32_t papp;          /* apparent power, VA */
    uint32_t pmax;          /* three phase: max power reached, W */
    char ppot[3];
    char hhphc;             /* HP/HC schedule group */
    char motdetat[7];
    bool triphase;
} tic_data_t;

typedef struct {
    uint32_t frames_ok;
    uint32_t frames_bad;     /* frames with at least one bad group */
    uint32_t groups_ok;
    uint32_t groups_bad;     /* checksum / format error */
    uint32_t frames_aborted; /* EOT or STX inside a frame */
} tic_stats_t;

typedef void (*tic_frame_cb_t)(const tic_data_t *data, bool frame_clean, void *ctx);

typedef struct {
    tic_data_t data;        /* last committed values */
    tic_data_t work;        /* values being assembled for the current frame */
    tic_stats_t stats;
    char group[64];
    uint8_t glen;
    bool in_frame;
    bool in_group;
    uint8_t frame_bad_groups;
    uint8_t frame_good_groups;
    tic_frame_cb_t cb;
    void *cb_ctx;
} tic_parser_t;

void tic_parser_init(tic_parser_t *p, tic_frame_cb_t cb, void *ctx);
void tic_parser_feed(tic_parser_t *p, const uint8_t *buf, size_t len);

/* Validate and decode one group "label SP value SP checksum" (without LF / CR). */
bool tic_group_check(const char *group, size_t len, char *label, size_t lsz, char *value, size_t vsz);

/* Plausibility of the energy indexes of `cur` compared with the last accepted
 * values `ref`, dt_ms later: an index may not decrease, nor increase faster
 * than the subscribed power allows (ISOUSC x 230 V x phases x 1.5, + 50 Wh).
 * The 6-bit TIC checksum lets about 1 corrupted group in 64 through: this
 * catches the resulting aberrant indexes. */
bool tic_indexes_plausible(const tic_data_t *ref, const tic_data_t *cur, uint32_t dt_ms);

/* Sum of all present energy indexes, Wh. */
uint64_t tic_total_wh(const tic_data_t *d);

/* Index currently being incremented according to PTEC, or -1. */
int tic_current_index(const tic_data_t *d);

#ifdef __cplusplus
}
#endif
