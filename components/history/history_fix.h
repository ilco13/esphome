#pragma once
/* Internal to the history component: see history.h for the public API. */
#include "history.h"

void history_fix_init(void);
/* Removes the approved corrections from records of resolution res (in place). */
void history_fix_apply(hist_res_t res, hist_rec_t *r, int n);
void history_linky_event_add(uint32_t ts, uint64_t from_wh, uint64_t to_wh);
void history_totals_invalidate(void);
