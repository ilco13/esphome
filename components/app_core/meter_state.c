#include "meter_state.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static meter_state_t s_state;
static SemaphoreHandle_t s_mutex;

void meter_state_init(void)
{
    memset(&s_state, 0, sizeof s_state);
    s_mutex = xSemaphoreCreateMutex();   /* priority inheritance protects core 1 writers */
}

void meter_state_get(meter_state_t *out)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_state;
    xSemaphoreGive(s_mutex);
}

meter_state_t *meter_state_lock(void)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    return &s_state;
}

void meter_state_unlock(void)
{
    xSemaphoreGive(s_mutex);
}

uint64_t meter_tic_offpeak_wh(const tic_data_t *d)
{
    static const int offpeak[] = {TIC_IDX_HCHC, TIC_IDX_EJPHN, TIC_IDX_BBRHCJB, TIC_IDX_BBRHCJW, TIC_IDX_BBRHCJR};
    uint64_t t = 0;
    for (size_t i = 0; i < sizeof offpeak / sizeof offpeak[0]; i++) {
        if (d->index_present & (1u << offpeak[i])) t += d->index[offpeak[i]];
    }
    return t;
}

bool meter_tic_tempo_wh(const tic_data_t *d, uint64_t out[3])
{
    static const int pairs[3][2] = {{TIC_IDX_BBRHCJB, TIC_IDX_BBRHPJB},
                                    {TIC_IDX_BBRHCJW, TIC_IDX_BBRHPJW},
                                    {TIC_IDX_BBRHCJR, TIC_IDX_BBRHPJR}};
    bool any = false;
    for (int c = 0; c < 3; c++) {
        out[c] = 0;
        for (int k = 0; k < 2; k++) {
            if (d->index_present & (1u << pairs[c][k])) {
                out[c] += d->index[pairs[c][k]];
                any = true;
            }
        }
    }
    return any;
}

int meter_tic_tariff(const tic_data_t *d)
{
    if (strncmp(d->optarif, "BBR", 3) == 0) return 4;
    if (strncmp(d->optarif, "EJP", 3) == 0) return 3;
    if (strncmp(d->optarif, "HC", 2) == 0) return 2;
    if (strncmp(d->optarif, "BASE", 4) == 0) return 1;
    /* OPTARIF not received yet: guess from the indexes */
    if (d->index_present & ((1u << TIC_IDX_BBRHCJB) | (1u << TIC_IDX_BBRHPJB))) return 4;
    if (d->index_present & (1u << TIC_IDX_EJPHN)) return 3;
    if (d->index_present & (1u << TIC_IDX_HCHC)) return 2;
    if (d->index_present & (1u << TIC_IDX_BASE)) return 1;
    return 0;
}
