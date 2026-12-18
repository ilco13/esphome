#pragma once
/* JSON views of the live state, shared by the web UI and MQTT. */
#include "cJSON.h"
#include "meter_state.h"
#include "history.h"

cJSON *state_json_linky(const meter_state_t *st, const hist_totals_t *today,
                        const hist_totals_t *month, const hist_totals_t *year);
cJSON *state_json_water(const meter_state_t *st, const hist_totals_t *today,
                        const hist_totals_t *month, const hist_totals_t *year);
cJSON *state_json_alarms(const meter_state_t *st);
/* {"ts":..,"linky":{..},"water":{..},"alarms":{..}} - caller frees */
cJSON *state_json_all(void);
