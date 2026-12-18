#include <string.h>
#include "test.h"
#include "tic_parser.h"

static char cks(const char *lv)
{
    unsigned s = 0;
    for (; *lv; lv++) s += (unsigned char)*lv;
    return (char)((s & 0x3F) + 0x20);
}

/* appends LF label SP value SP cks CR */
static size_t add_group(char *buf, size_t pos, const char *label, const char *value, int corrupt)
{
    char lv[64];
    snprintf(lv, sizeof lv, "%s %s", label, value);
    pos += (size_t)snprintf(buf + pos, 128, "\n%s %c\r", lv, cks(lv) + (corrupt ? 1 : 0));
    return pos;
}

static int cb_count, cb_clean;
static tic_data_t cb_last;
static void cb(const tic_data_t *d, bool clean, void *ctx)
{
    (void)ctx;
    cb_count++;
    cb_clean += clean;
    cb_last = *d;
}

static size_t hc_frame(char *b, uint32_t hchc, uint32_t hchp, int corrupt_papp)
{
    size_t n = 0;
    char v[16];
    b[n++] = 0x02;
    n = add_group(b, n, "ADCO", "031762120162", 0);
    n = add_group(b, n, "OPTARIF", "HC..", 0);
    n = add_group(b, n, "ISOUSC", "45", 0);
    snprintf(v, sizeof v, "%09u", hchc); n = add_group(b, n, "HCHC", v, 0);
    snprintf(v, sizeof v, "%09u", hchp); n = add_group(b, n, "HCHP", v, 0);
    n = add_group(b, n, "PTEC", "HP..", 0);
    n = add_group(b, n, "IINST", "002", 0);
    n = add_group(b, n, "IMAX", "090", 0);
    n = add_group(b, n, "PAPP", "00450", corrupt_papp);
    n = add_group(b, n, "HHPHC", "A", 0);
    n = add_group(b, n, "MOTDETAT", "000000", 0);
    b[n++] = 0x03;
    return n;
}

static void test_known_checksum(void)
{
    char l[16], v[16];
    CHECK(tic_group_check("IINST 002 Y", 11, l, sizeof l, v, sizeof v));
    CHECK(strcmp(l, "IINST") == 0);
    CHECK(strcmp(v, "002") == 0);
    CHECK(!tic_group_check("IINST 002 Z", 11, l, sizeof l, v, sizeof v));
    CHECK(!tic_group_check("IINST002Y", 9, l, sizeof l, v, sizeof v));
    CHECK(!tic_group_check("", 0, l, sizeof l, v, sizeof v));
}

static void test_full_frame(void)
{
    tic_parser_t p;
    char b[512];
    cb_count = cb_clean = 0;
    tic_parser_init(&p, cb, NULL);
    size_t n = hc_frame(b, 52890470, 49126843, 0);
    tic_parser_feed(&p, (uint8_t *)b, n);
    CHECK_EQ(cb_count, 1);
    CHECK_EQ(cb_clean, 1);
    CHECK(strcmp(cb_last.adco, "031762120162") == 0);
    CHECK(strcmp(cb_last.optarif, "HC..") == 0);
    CHECK_EQ(cb_last.isousc, 45);
    CHECK_EQ(cb_last.index[TIC_IDX_HCHC], 52890470);
    CHECK_EQ(cb_last.index[TIC_IDX_HCHP], 49126843);
    CHECK_EQ(cb_last.papp, 450);
    CHECK_EQ(cb_last.iinst[0], 2);
    CHECK_EQ(cb_last.hhphc, 'A');
    CHECK(!cb_last.triphase);
    CHECK_EQ(tic_total_wh(&cb_last), 52890470ull + 49126843ull);
    CHECK_EQ(tic_current_index(&cb_last), TIC_IDX_HCHP);
    CHECK_EQ(p.stats.frames_ok, 1);
}

static void test_byte_by_byte_and_parity_bit(void)
{
    tic_parser_t p;
    char b[512];
    cb_count = 0;
    tic_parser_init(&p, cb, NULL);
    size_t n = hc_frame(b, 1, 2, 0);
    for (size_t i = 0; i < n; i++) {
        uint8_t c = (uint8_t)b[i] | 0x80;   /* parity bit left set: must be masked */
        tic_parser_feed(&p, &c, 1);
    }
    CHECK_EQ(cb_count, 1);
    CHECK_EQ(cb_last.index[TIC_IDX_HCHP], 2);
}

static void test_corrupted_group_keeps_old_value(void)
{
    tic_parser_t p;
    char b[512];
    cb_count = cb_clean = 0;
    tic_parser_init(&p, cb, NULL);
    size_t n = hc_frame(b, 100, 200, 0);
    tic_parser_feed(&p, (uint8_t *)b, n);
    /* second frame: PAPP corrupted -> keeps 450, indexes updated */
    n = hc_frame(b, 101, 201, 1);
    char *pp = strstr(b, "PAPP 00450");
    pp[7] = '9';                       /* value changed too, checksum wrong anyway */
    tic_parser_feed(&p, (uint8_t *)b, n);
    CHECK_EQ(cb_count, 2);
    CHECK_EQ(cb_clean, 1);
    CHECK_EQ(cb_last.papp, 450);
    CHECK_EQ(cb_last.index[TIC_IDX_HCHC], 101);
    CHECK_EQ(p.stats.groups_bad, 1);
    CHECK_EQ(p.stats.frames_bad, 1);
}

static void test_garbage_and_abort(void)
{
    tic_parser_t p;
    char b[512];
    cb_count = 0;
    tic_parser_init(&p, cb, NULL);
    /* noise before any STX is ignored */
    const char noise[] = "\xff\x13garbage\r\n\x01";
    tic_parser_feed(&p, (const uint8_t *)noise, sizeof noise - 1);
    /* frame interrupted by EOT */
    size_t n = hc_frame(b, 5, 6, 0);
    b[n / 2] = 0x04;
    tic_parser_feed(&p, (uint8_t *)b, n);
    CHECK_EQ(cb_count, 0);
    CHECK_EQ(p.stats.frames_aborted, 1);
    /* next good frame is accepted */
    n = hc_frame(b, 5, 6, 0);
    tic_parser_feed(&p, (uint8_t *)b, n);
    CHECK_EQ(cb_count, 1);
    /* overlong group */
    char big[200];
    size_t k = 0;
    big[k++] = 0x02; big[k++] = '\n';
    for (int i = 0; i < 150; i++) big[k++] = 'A';
    big[k++] = '\r'; big[k++] = 0x03;
    tic_parser_feed(&p, (uint8_t *)big, k);
    CHECK_EQ(cb_count, 1);
}

static void test_triphase_short_frame(void)
{
    tic_parser_t p;
    char b[512];
    size_t n = 0;
    cb_count = 0;
    tic_parser_init(&p, cb, NULL);
    b[n++] = 0x02;
    n = add_group(b, n, "BASE", "001234567", 0);
    n = add_group(b, n, "IINST1", "010", 0);
    n = add_group(b, n, "IINST2", "011", 0);
    n = add_group(b, n, "IINST3", "012", 0);
    n = add_group(b, n, "PAPP", "07000", 0);
    n = add_group(b, n, "PTEC", "TH..", 0);
    b[n++] = 0x03;
    /* short alert frame */
    b[n++] = 0x02;
    n = add_group(b, n, "ADIR1", "050", 0);
    n = add_group(b, n, "IINST1", "050", 0);
    b[n++] = 0x03;
    tic_parser_feed(&p, (uint8_t *)b, n);
    CHECK_EQ(cb_count, 2);
    CHECK(cb_last.triphase);
    CHECK_EQ(cb_last.adir[0], 50);
    CHECK_EQ(cb_last.iinst[0], 50);
    CHECK_EQ(cb_last.iinst[2], 12);
    CHECK_EQ(cb_last.index[TIC_IDX_BASE], 1234567);   /* kept from the long frame */
    CHECK_EQ(tic_current_index(&cb_last), TIC_IDX_BASE);
}

static void test_plausibility(void)
{
    tic_data_t a = {0}, b;
    a.isousc = 45;                       /* 45 A x 230 V x 1.5 = 15.5 kW */
    a.index[TIC_IDX_HCHC] = 1000000;
    a.index[TIC_IDX_HCHP] = 2000000;
    a.index_present = (1u << TIC_IDX_HCHC) | (1u << TIC_IDX_HCHP);
    b = a;
    b.index[TIC_IDX_HCHP] += 10;         /* normal: 10 Wh in 2 s is 18 kW... */
    CHECK(tic_indexes_plausible(&a, &b, 2000));       /* ...but within the 50 Wh margin */
    b.index[TIC_IDX_HCHP] = a.index[TIC_IDX_HCHP] + 5000;
    CHECK(!tic_indexes_plausible(&a, &b, 2000));      /* +5 kWh in 2 s: corrupted digit */
    CHECK(tic_indexes_plausible(&a, &b, 3600000));    /* +5 kWh in 1 h: possible */
    b = a;
    b.index[TIC_IDX_HCHC] -= 1;
    CHECK(!tic_indexes_plausible(&a, &b, 2000));      /* never decreases */
    b = a;
    b.index[TIC_IDX_HCHC] += 90000000;   /* 1 -> 9 in the high digit */
    CHECK(!tic_indexes_plausible(&a, &b, 60000));
}

void run_tic_tests(void)
{
    RUN(test_plausibility);
    RUN(test_known_checksum);
    RUN(test_full_frame);
    RUN(test_byte_by_byte_and_parity_bit);
    RUN(test_corrupted_group_keeps_old_value);
    RUN(test_garbage_and_abort);
    RUN(test_triphase_short_frame);
}
