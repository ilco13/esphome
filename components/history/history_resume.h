#pragma once
/*
 * After a reboot, the hour or day in progress is rebuilt from the shorter
 * records already in flash (hours of the day, minutes of the hour).
 * Pure C, also built by test/host.
 */
#include <stdbool.h>
#include "history.h"

typedef struct {
    int n;                          /* records merged */
    bool linky_ok, water_ok;        /* start values below are known */
    uint64_t linky0, offpeak0;      /* Linky index at the start of the first record */
    uint64_t water0;                /* same for water... */
    uint32_t water_end;             /* ...before the index corrections made after this time */
    uint64_t tempo_wh[3];
    uint64_t papp_sum;
    uint32_t papp_n;
    uint16_t papp_max, iinst_max;
    bool linky_gap;
    uint8_t temp_min;               /* temp_pack() format, 0 = none */
} hist_resume_t;

/* Merges one record lasting `secs`. Call with the oldest first. */
void hist_resume_add(hist_resume_t *s, const hist_rec_t *r, uint32_t secs);
