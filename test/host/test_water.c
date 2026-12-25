#include <stdlib.h>
#include "test.h"
#include "water_logic.h"

/* Simulates `ms` milliseconds of a constant raw level. */
static uint32_t now;
static void hold(pulse_counter_t *p, bool active, uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) pulse_step(p, active, ++now);
}

static void test_clean_pulses(void)
{
    pulse_counter_t p;
    now = 0;
    pulse_init(&p, 20, 20, 30);
    for (int i = 0; i < 100; i++) {
        hold(&p, true, 100);
        hold(&p, false, 900);
    }
    CHECK_EQ(p.accepted, 100);
    CHECK_EQ(p.rejected, 0);
    CHECK_EQ(p.last_interval_ms, 1000);
}

static void test_short_spikes_ignored(void)
{
    pulse_counter_t p;
    now = 0;
    pulse_init(&p, 20, 20, 30);
    /* 50 Hz-like spikes of 2 ms every 10 ms for 10 s: must never count */
    for (int i = 0; i < 1000; i++) {
        hold(&p, true, 2);
        hold(&p, false, 8);
    }
    CHECK_EQ(p.accepted, 0);
}

static void test_glitch_inside_pulse(void)
{
    pulse_counter_t p;
    now = 0;
    pulse_init(&p, 20, 20, 30);
    /* real 100 ms pulse with 1 ms drop-outs every 5 ms: one pulse */
    for (int k = 0; k < 20; k++) { hold(&p, true, 4); hold(&p, false, 1); }
    hold(&p, false, 500);
    CHECK_EQ(p.accepted, 1);
}

static void test_noisy_pulses_random(void)
{
    pulse_counter_t p;
    now = 0;
    srand(42);
    pulse_init(&p, 20, 20, 30);
    /* 1000 x (80 ms pulse, 1 s gap) with 5 % random bit flips */
    for (int i = 0; i < 1000; i++) {
        for (int t = 0; t < 1080; t++) {
            bool lvl = t < 80;
            if (rand() % 100 < 5) lvl = !lvl;
            pulse_step(&p, lvl, ++now);
        }
    }
    CHECK_EQ(p.accepted, 1000);
}

static void test_rate_limit(void)
{
    pulse_counter_t p;
    now = 0;
    pulse_init(&p, 20, 20, 30);          /* min interval 333 ms */
    hold(&p, true, 30); hold(&p, false, 30);
    hold(&p, true, 30); hold(&p, false, 30);  /* 60 ms later: too fast */
    CHECK_EQ(p.accepted, 1);
    CHECK_EQ(p.rejected, 1);
    hold(&p, false, 400);
    hold(&p, true, 30);
    CHECK_EQ(p.accepted, 2);
}

static void test_flow(void)
{
    CHECK(flow_lpm(0, 0, 100, false, 1) == 0.0f);
    float f = flow_lpm(10000, 6000, 10500, true, 1);   /* 1 L / 6 s = 10 L/min */
    CHECK(f > 9.99f && f < 10.01f);
    f = flow_lpm(10000, 6000, 22000, true, 1);          /* 12 s since: decays to 5 */
    CHECK(f > 4.99f && f < 5.01f);
    CHECK(flow_lpm(10000, 6000, 80000, true, 1) == 0.0f);
}

static void test_leak(void)
{
    leak_det_t l = {0};
    l.continuous_min = 30;
    l.night_start_h = 23;
    l.night_end_h = 5;
    l.night_max_l = 10;
    leak_init(&l);

    CHECK(hour_in_window(23, 23, 5));
    CHECK(hour_in_window(2, 23, 5));
    CHECK(!hour_in_window(5, 23, 5));
    CHECK(!hour_in_window(12, 23, 5));
    CHECK(hour_in_window(2, 1, 5));
    CHECK(!hour_in_window(-1, 1, 5));

    /* daytime, 29 min continuous flow: no alarm; 30 min: alarm */
    for (uint32_t s = 0; s < 29 * 60; s++) leak_tick(&l, s, true, 12);
    CHECK_EQ(l.active, 0);
    for (uint32_t s = 29 * 60; s <= 30 * 60; s++) leak_tick(&l, s, true, 12);
    CHECK(l.active & LEAK_CONTINUOUS);
    leak_ack(&l);
    CHECK_EQ(l.active, 0);

    /* night: 10 L ok, 11 L alarm */
    leak_tick(&l, 100000, false, 23);
    leak_on_pulse(&l, 10);
    leak_tick(&l, 100001, false, 23);
    CHECK_EQ(l.active, 0);
    leak_on_pulse(&l, 1);
    leak_tick(&l, 100002, false, 0);
    CHECK(l.active & LEAK_NIGHT);
    leak_ack(&l);
    /* new night resets the counter */
    leak_tick(&l, 100003, false, 12);
    leak_tick(&l, 100004, false, 23);
    leak_on_pulse(&l, 5);
    leak_tick(&l, 100005, false, 23);
    CHECK_EQ(l.active, 0);

    /* absence mode */
    l.absence = true;
    leak_on_pulse(&l, 1);
    CHECK(l.active & LEAK_ABSENCE);
}

static void test_corrections_since(void)
{
    /* newest first, as in the log */
    const water_correction_t log[] = {{3000, 1541500, 1516500}, {2000, 100, 150}, {0, 5, 900000}, {1000, 10, 100}};
    CHECK_EQ(water_corrections_since(log, 4, 3001), 0);
    CHECK_EQ(water_corrections_since(log, 4, 3000), -25000);
    CHECK_EQ(water_corrections_since(log, 4, 1500), -24950);
    CHECK_EQ(water_corrections_since(log, 4, 0), -24860);     /* undated entry ignored */
    CHECK_EQ(water_corrections_since(log, 0, 0), 0);
}

void run_water_tests(void)
{
    RUN(test_corrections_since);
    RUN(test_clean_pulses);
    RUN(test_short_spikes_ignored);
    RUN(test_glitch_inside_pulse);
    RUN(test_noisy_pulses_random);
    RUN(test_rate_limit);
    RUN(test_flow);
    RUN(test_leak);
}
