#pragma once
#include <stdbool.h>
#include "history.h"

/* microSD CSV export (onboard TF slot, SDMMC 4-bit). Missing card = no-op. */
void history_sd_init(void);
bool history_sd_mounted(void);
void history_sd_append(bool daily, const hist_rec_t *r);
