#include "history_resume.h"
#include "temp_logic.h"

void hist_resume_add(hist_resume_t *s, const hist_rec_t *r, uint32_t secs)
{
    s->n++;
    if (!s->linky_ok && r->linky_total_wh && r->linky_total_wh >= r->wh && r->offpeak_total_wh >= r->wh_offpeak) {
        s->linky_ok = true;
        s->linky0 = r->linky_total_wh - r->wh;
        s->offpeak0 = r->offpeak_total_wh - r->wh_offpeak;
    }
    if (!s->water_ok && (r->flags & HIST_F_WATER) && r->water_index_l >= r->water_l) {
        s->water_ok = true;
        s->water0 = r->water_index_l - r->water_l;
        s->water_end = r->ts + secs;
    }
    if (!(r->flags & HIST_F_LINKY)) s->linky_gap = true;
    for (int c = 0; c < 3; c++) s->tempo_wh[c] += (uint64_t)r->tempo_daw[c] * 10;
    if (r->papp_max) {                      /* 0 = no Linky sample in this record */
        s->papp_sum += (uint64_t)r->papp_avg * secs;
        s->papp_n += secs;
    }
    if (r->papp_max > s->papp_max) s->papp_max = r->papp_max;
    if (r->iinst_max > s->iinst_max) s->iinst_max = r->iinst_max;
    int a, b;
    if (temp_unpack(r->temp_min, &a) && (!temp_unpack(s->temp_min, &b) || a < b)) s->temp_min = r->temp_min;
}
