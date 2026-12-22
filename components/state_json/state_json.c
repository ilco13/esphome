#include "state_json.h"
#include <time.h>
#include <string.h>
#include "esp_timer.h"
#include "water_logic.h"
#include "history.h"

static void add_u64(cJSON *o, const char *k, uint64_t v) { cJSON_AddNumberToObject(o, k, (double)v); }

static double pct1(uint64_t part, uint64_t total)
{
    return total ? (double)((int64_t)(1000.0 * (double)part / (double)total + 0.5)) / 10.0 : 0;
}

/* {"wh":..,"hc_wh":..,"hp_wh":..,"hc_pct":..,"hp_pct":..[,"tempo_wh":[b,w,r],"tempo_pct":[..]]} */
static void add_period(cJSON *o, const char *name, const hist_totals_t *t, int tariff)
{
    cJSON *p = cJSON_AddObjectToObject(o, name);
    add_u64(p, "wh", t->wh);
    if (tariff == 1) return;                         /* Base: no split */
    add_u64(p, "hc_wh", t->wh_offpeak);
    add_u64(p, "hp_wh", t->wh - t->wh_offpeak);
    cJSON_AddNumberToObject(p, "hc_pct", pct1(t->wh_offpeak, t->wh));
    cJSON_AddNumberToObject(p, "hp_pct", t->wh ? 100.0 - pct1(t->wh_offpeak, t->wh) : 0);
    if (tariff == 4) {
        cJSON *a = cJSON_AddArrayToObject(p, "tempo_wh");
        cJSON *b = cJSON_AddArrayToObject(p, "tempo_pct");
        uint64_t sum = t->tempo_wh[0] + t->tempo_wh[1] + t->tempo_wh[2];
        for (int c = 0; c < 3; c++) {
            cJSON_AddItemToArray(a, cJSON_CreateNumber((double)t->tempo_wh[c]));
            cJSON_AddItemToArray(b, cJSON_CreateNumber(pct1(t->tempo_wh[c], sum)));
        }
    }
}

cJSON *state_json_linky(const meter_state_t *st, const hist_totals_t *today,
                        const hist_totals_t *month, const hist_totals_t *year)
{
    cJSON *o = cJSON_CreateObject();
    const tic_data_t *t = &st->tic;
    cJSON_AddBoolToObject(o, "ok", st->tic_valid && !st->tic_lost);
    cJSON_AddStringToObject(o, "mode", st->tic_standard ? "standard" : "historique");
    if (!st->tic_valid) return o;
    cJSON_AddStringToObject(o, "adco", t->adco);
    cJSON_AddStringToObject(o, "optarif", t->optarif);
    cJSON_AddStringToObject(o, "ptec", t->ptec);
    static const char *const contrats[] = {"inconnu", "base", "hchp", "ejp", "tempo"};
    int tariff = meter_tic_tariff(t);
    cJSON_AddStringToObject(o, "contrat", contrats[tariff]);
    /* simple period name: HC / HP / Base / HN / PM, and the Tempo colour */
    const char *periode = strncmp(t->ptec, "TH", 2) == 0 ? "Base"
                        : strncmp(t->ptec, "HC", 2) == 0 ? "HC"
                        : strncmp(t->ptec, "HP", 2) == 0 ? "HP"
                        : strncmp(t->ptec, "HN", 2) == 0 ? "HN"
                        : strncmp(t->ptec, "PM", 2) == 0 ? "PM" : "";
    if (periode[0]) cJSON_AddStringToObject(o, "periode", periode);
    if (tariff == 4 && strlen(t->ptec) >= 4 && t->ptec[2] == 'J') {
        const char c = t->ptec[3];
        cJSON_AddStringToObject(o, "couleur", c == 'B' ? "bleu" : c == 'W' ? "blanc" : c == 'R' ? "rouge" : "?");
    }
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
    if (t->motdetat[0]) cJSON_AddStringToObject(o, "motdetat", t->motdetat);
    if (t->standard) {
        if (t->ngtf[0]) cJSON_AddStringToObject(o, "offre", t->ngtf);
        if (t->ltarf[0]) cJSON_AddStringToObject(o, "libelle_tarif", t->ltarf);
        if (t->triphase) {
            cJSON *u = cJSON_AddArrayToObject(o, "tension");
            for (int i = 0; i < 3; i++) cJSON_AddItemToArray(u, cJSON_CreateNumber(t->urms[i]));
        } else if (t->urms[0]) {
            cJSON_AddNumberToObject(o, "tension", t->urms[0]);
        }
    }
    if (t->producer) {                 /* solar etc.: energy fed into the grid */
        add_u64(o, "injection_wh", t->eait);
        cJSON_AddNumberToObject(o, "papp_injectee", t->sinsti);
    }
    cJSON *idx = cJSON_AddObjectToObject(o, "index");
    for (int i = 0; i < TIC_IDX_COUNT; i++) {
        if (t->index_present & (1u << i)) add_u64(idx, tic_index_labels[i], t->index[i]);
    }
    int cur = tic_current_index(t);
    if (cur >= 0) cJSON_AddStringToObject(o, "index_courant", tic_index_labels[cur]);
    add_u64(o, "total_wh", tic_total_wh(t));
    if (today) add_period(o, "today", today, tariff);
    if (month) add_period(o, "month", month, tariff);
    if (year) add_period(o, "year", year, tariff);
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
    if (st->temp_enabled) {            /* pipe temperature: null while there is no recent value */
        if (st->temp_ok) {
            int t10 = (int)(st->temp_c * 10.0f + (st->temp_c < 0 ? -0.5f : 0.5f));
            cJSON_AddNumberToObject(o, "temp_c", t10 / 10.0);
        } else {
            cJSON_AddNullToObject(o, "temp_c");
        }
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
    cJSON_AddNumberToObject(o, "frost", st->frost);          /* 0 none, 1 warning, 2 alarm */
    cJSON_AddBoolToObject(o, "temp_lost", st->temp_lost);
    cJSON_AddNumberToObject(o, "anomalies", history_anomalies(NULL, 0));   /* aberrant values awaiting review */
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
    cJSON *l = state_json_linky(&st, &td, &mo, &yr);
    cJSON_DeleteItemFromObject(l, "adco");      /* readable without login: no meter identifier (MQTT keeps it) */
    cJSON_AddItemToObject(o, "linky", l);
    cJSON_AddItemToObject(o, "water", state_json_water(&st, &td, &mo, &yr));
    cJSON_AddItemToObject(o, "alarms", state_json_alarms(&st));
    return o;
}
