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
