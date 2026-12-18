#include "state_json.h"
#include <time.h>
#include "esp_timer.h"
#include "water_logic.h"

static void add_u64(cJSON *o, const char *k, uint64_t v) { cJSON_AddNumberToObject(o, k, (double)v); }

cJSON *state_json_linky(const meter_state_t *st, const hist_totals_t *today,
                        const hist_totals_t *month, const hist_totals_t *year)
{
    cJSON *o = cJSON_CreateObject();
    const tic_data_t *t = &st->tic;
    cJSON_AddBoolToObject(o, "ok", st->tic_valid && !st->tic_lost);
    if (!st->tic_valid) return o;
    cJSON_AddStringToObject(o, "adco", t->adco);
    cJSON_AddStringToObject(o, "optarif", t->optarif);
    cJSON_AddStringToObject(o, "ptec", t->ptec);
    if (t->demain[0]) cJSON_AddStringToObject(o, "demain", t->demain);
    cJSON_AddNumberToObject(o, "isousc", t->isousc);
    cJSON_AddNumberToObject(o, "papp", t->papp);
    cJSON_AddBoolToObject(o, "triphase", t->triphase);
    if (t->triphase) {
        cJSON *a = cJSON_AddArrayToObject(o, "iinst");
        cJSON *m = cJSON_AddArrayToObject(o, "imax");
        for (int i = 0; i < 3; i++) {
            cJSON_AddItemToArray(a, cJSON_CreateNumber(t->iinst[i]));
            cJSON_AddItemToArray(m, cJSON_CreateNumber(t->imax[i]));
        }
        cJSON_AddNumberToObject(o, "pmax", t->pmax);
        if (t->ppot[0]) cJSON_AddStringToObject(o, "ppot", t->ppot);
    } else {
        cJSON_AddNumberToObject(o, "iinst", t->iinst[0]);
        cJSON_AddNumberToObject(o, "imax", t->imax[0]);
    }
    cJSON_AddNumberToObject(o, "adps", t->adps);
    if (t->hhphc) {
        char h[2] = {t->hhphc, 0};
        cJSON_AddStringToObject(o, "hhphc", h);
    }
    cJSON_AddStringToObject(o, "motdetat", t->motdetat);
    cJSON *idx = cJSON_AddObjectToObject(o, "index");
    for (int i = 0; i < TIC_IDX_COUNT; i++) {
        if (t->index_present & (1u << i)) add_u64(idx, tic_index_labels[i], t->index[i]);
    }
    int cur = tic_current_index(t);
    if (cur >= 0) cJSON_AddStringToObject(o, "index_courant", tic_index_labels[cur]);
    add_u64(o, "total_wh", tic_total_wh(t));
    if (today) { add_u64(o, "today_wh", today->wh); add_u64(o, "today_wh_hc", today->wh_offpeak); }
    if (month) { add_u64(o, "month_wh", month->wh); add_u64(o, "month_wh_hc", month->wh_offpeak); }
    if (year) { add_u64(o, "year_wh", year->wh); add_u64(o, "year_wh_hc", year->wh_offpeak); }
    return o;
}

cJSON *state_json_water(const meter_state_t *st, const hist_totals_t *today,
                        const hist_totals_t *month, const hist_totals_t *year)
{
    cJSON *o = cJSON_CreateObject();
    add_u64(o, "index_l", st->water_index_l);
    cJSON_AddNumberToObject(o, "index_m3", (double)st->water_index_l / 1000.0);
    cJSON_AddNumberToObject(o, "flow_lpm", (double)((int)(st->flow_lpm * 100.0f + 0.5f)) / 100.0);
    if (today) add_u64(o, "today_l", today->water_l);
    if (month) add_u64(o, "month_l", month->water_l);
    if (year) add_u64(o, "year_l", year->water_l);
    cJSON_AddNumberToObject(o, "pulses_boot", st->pulses_boot);
    cJSON_AddNumberToObject(o, "rejected", st->pulses_rejected);
    if (st->last_pulse_us) {
        cJSON_AddNumberToObject(o, "last_pulse_s_ago",
                                (double)((esp_timer_get_time() - st->last_pulse_us) / 1000000));
    }
    return o;
}

cJSON *state_json_alarms(const meter_state_t *st)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "leak", st->leak != 0);
    cJSON *r = cJSON_AddArrayToObject(o, "leak_reasons");
    if (st->leak & LEAK_CONTINUOUS) cJSON_AddItemToArray(r, cJSON_CreateString("continuous"));
    if (st->leak & LEAK_NIGHT) cJSON_AddItemToArray(r, cJSON_CreateString("night"));
    if (st->leak & LEAK_ABSENCE) cJSON_AddItemToArray(r, cJSON_CreateString("absence"));
    cJSON_AddBoolToObject(o, "tamper", st->tamper);
    cJSON_AddBoolToObject(o, "tic_lost", st->tic_lost);
    return o;
}

cJSON *state_json_all(void)
{
    meter_state_t st;
    meter_state_get(&st);
    hist_totals_t td, mo, yr;
    history_get_totals(&td, &mo, &yr);
    cJSON *o = cJSON_CreateObject();
    time_t now = time(NULL);
    cJSON_AddNumberToObject(o, "ts", now > 1700000000 ? (double)now : 0);
    cJSON_AddItemToObject(o, "linky", state_json_linky(&st, &td, &mo, &yr));
    cJSON_AddItemToObject(o, "water", state_json_water(&st, &td, &mo, &yr));
    cJSON_AddItemToObject(o, "alarms", state_json_alarms(&st));
    return o;
}
