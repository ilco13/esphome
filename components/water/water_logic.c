#include "water_logic.h"
#include <string.h>

/* ---------------- debounce (integrator) ----------------
 * The integrator counts up while the raw input differs from the debounced
 * level and counts down (not reset) while it agrees. A short glitch inside a
 * real pulse therefore only delays acceptance instead of restarting it, and a
 * burst of noise never reaches the threshold unless it is mostly "on".
 */
WATER_IRAM void deb_init(deb_ch_t *d, uint16_t th_active_ms, uint16_t th_idle_ms, bool initial_active)
{
    d->level = initial_active ? 1 : 0;
    d->integ = 0;
    d->th_active = th_active_ms ? th_active_ms : 1;
    d->th_idle = th_idle_ms ? th_idle_ms : 1;
}

WATER_IRAM int deb_step(deb_ch_t *d, bool raw_active)
{
    uint8_t raw = raw_active ? 1 : 0;
    if (raw != d->level) {
        d->integ++;
        uint16_t th = raw ? d->th_active : d->th_idle;
        if (d->integ >= th) {
            d->level = raw;
            d->integ = 0;
            return raw ? DEB_TO_ACTIVE : DEB_TO_IDLE;
        }
    } else if (d->integ > 0) {
        d->integ--;
    }
    return DEB_NONE;
}

/* ---------------- pulse counter ---------------- */
void pulse_init(pulse_counter_t *p, uint16_t min_active_ms, uint16_t min_idle_ms, uint16_t max_rate_x10)
{
    memset(p, 0, sizeof(*p));
    deb_init(&p->deb, min_active_ms, min_idle_ms, false);
    p->min_interval_ms = max_rate_x10 ? (10000u / max_rate_x10) : 0;
}

WATER_IRAM int pulse_step(pulse_counter_t *p, bool raw_active, uint32_t now_ms)
{
    if (deb_step(&p->deb, raw_active) != DEB_TO_ACTIVE) return PULSE_NONE;
    if (p->has_last) {
        uint32_t dt = now_ms - p->last_accept_ms;
        if (p->min_interval_ms && dt < p->min_interval_ms) {
            p->rejected++;
            return PULSE_REJECTED;
        }
        p->last_interval_ms = dt;
    }
    p->last_accept_ms = now_ms;
    p->has_last = true;
    p->accepted++;
    return PULSE_ACCEPTED;
}

/* ---------------- flow ---------------- */
float flow_lpm(uint32_t last_pulse_ms, uint32_t last_interval_ms, uint32_t now_ms,
               bool has_pulse, uint16_t liters_per_pulse)
{
    if (!has_pulse) return 0.0f;
    uint32_t since = now_ms - last_pulse_ms;
    if (since > 60000u) return 0.0f;
    if (last_interval_ms == 0) return 0.0f;         /* single pulse: unknown */
    uint32_t iv = last_interval_ms;
    if (since > iv) iv = since;                      /* decay: never faster than reality */
    return 60000.0f * (float)liters_per_pulse / (float)iv;
}

/* ---------------- leak detection ---------------- */
void leak_init(leak_det_t *l)
{
    uint16_t c = l->continuous_min;
    uint8_t s = l->night_start_h, e = l->night_end_h;
    uint16_t m = l->night_max_l;
    bool a = l->absence;
    memset(l, 0, sizeof(*l));
    l->continuous_min = c;
    l->night_start_h = s;
    l->night_end_h = e;
    l->night_max_l = m;
    l->absence = a;
}

bool hour_in_window(int hour, uint8_t start, uint8_t end)
{
    if (hour < 0 || start == end) return false;
    if (start < end) return hour >= start && hour < end;
    return hour >= start || hour < end;            /* wraps midnight */
}

void leak_on_pulse(leak_det_t *l, uint32_t liters)
{
    if (l->in_night) l->night_liters += liters;
    if (l->absence) l->active |= LEAK_ABSENCE;
}

void leak_tick(leak_det_t *l, uint32_t now_s, bool flowing, int local_hour)
{
    /* continuous flow */
    if (flowing && !l->flowing) l->flow_start_s = now_s;
    l->flowing = flowing;
    if (l->continuous_min && flowing &&
        now_s - l->flow_start_s >= (uint32_t)l->continuous_min * 60u) {
        l->active |= LEAK_CONTINUOUS;
    }

    /* night window */
    bool night = hour_in_window(local_hour, l->night_start_h, l->night_end_h);
    if (night && !l->in_night) l->night_liters = 0;
    l->in_night = night;
    if (night && l->night_max_l && l->night_liters > l->night_max_l) {
        l->active |= LEAK_NIGHT;
    }
}

void leak_ack(leak_det_t *l)
{
    l->active = 0;
    l->night_liters = 0;
    l->flowing = false;     /* restart the continuous-flow timer */
}

int64_t water_corrections_since(const water_correction_t *log, int n, int64_t since)
{
    int64_t d = 0;
    for (int i = 0; i < n; i++) {
        if (log[i].ts > 0 && log[i].ts >= since) d += (int64_t)log[i].new_l - (int64_t)log[i].old_l;
    }
    return d;
}
