#include "test.h"
#include "history_resume.h"

/* First day with a Linky: no earlier day record, reboots during the day. */
static void test_resume_first_day(void)
{
    hist_resume_t s = {0};
    const hist_rec_t recs[] = {
        {.ts = 17 * 3600, .water_l = 32, .water_index_l = 1541110, .flags = HIST_F_WATER},     /* no Linky yet */
        {.ts = 18 * 3600, .wh = 404, .linky_total_wh = 33120404, .offpeak_total_wh = 16598333, .water_l = 58, .water_index_l = 1541168,
         .papp_avg = 3000, .papp_max = 5000, .iinst_max = 22, .flags = HIST_F_WATER | HIST_F_LINKY, .temp_min = 0},
        {.ts = 19 * 3600, .wh = 3731, .linky_total_wh = 33124135, .offpeak_total_wh = 16598333, .papp_avg = 3600, .papp_max = 8000,
         .iinst_max = 35, .flags = HIST_F_WATER | HIST_F_LINKY, .temp_min = 90, .tempo_daw = {373, 0, 0}},
    };
    for (int i = 0; i < 3; i++) hist_resume_add(&s, &recs[i], 3600);
    const hist_rec_t minute = {.ts = 20 * 3600, .wh = 60, .wh_offpeak = 60, .linky_total_wh = 33124195, .offpeak_total_wh = 16598393,
                               .papp_avg = 3600, .papp_max = 3700, .iinst_max = 16, .flags = HIST_F_LINKY, .temp_min = 88, .tempo_daw = {6, 0, 0}};
    hist_resume_add(&s, &minute, 60);
    CHECK_EQ(s.n, 4);
    CHECK(s.linky_ok && s.water_ok);
    CHECK_EQ(s.linky0, 33120000);                    /* so today = 404 + 3731 + 60 + what follows */
    CHECK_EQ(33124195 - s.linky0, 404 + 3731 + 60);
    CHECK_EQ(s.offpeak0, 16598333);
    CHECK_EQ(s.water0, 1541078);
    CHECK_EQ(s.water_end, 18 * 3600);
    CHECK_EQ(s.tempo_wh[0], 3790);
    CHECK_EQ(s.papp_max, 8000);
    CHECK_EQ(s.iinst_max, 35);
    CHECK_EQ(s.papp_n, 7260);
    CHECK_EQ(s.papp_sum / s.papp_n, (3000ull * 3600 + 3600ull * 3660) / 7260);
    CHECK_EQ(s.temp_min, 88);
    CHECK(s.linky_gap);                              /* the 17 h record had no Linky */
}

static void test_resume_nothing(void)
{
    hist_resume_t s = {0};
    const hist_rec_t empty = {.ts = 3600};
    hist_resume_add(&s, &empty, 3600);
    CHECK(!s.linky_ok && !s.water_ok);
    CHECK_EQ(s.papp_n, 0);
    CHECK_EQ(s.temp_min, 0);
}

void run_resume_tests(void)
{
    RUN(test_resume_first_day);
    RUN(test_resume_nothing);
}
