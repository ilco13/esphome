#include "test.h"
#include "web_guard.h"

#define S 1000000LL

/* Client transferring n bytes every period; returns the seconds before it is dropped, or -1. */
static int drip(int64_t period, int n, bool long_ok, int max_s)
{
    io_guard_t g;
    io_guard_reset(&g, 5);
    int64_t t = 1000 * S, t0 = t;
    while (t - t0 < max_s * S) {
        if (!io_guard_before(&g, 5, t)) return (int)((t - t0) / S);
        g.long_ok = long_ok;
        io_guard_after(&g, t, t + period, n);
        t += period + 100;
    }
    return -1;
}

void run_guard_tests(void)
{
    /* nothing sent (5 s timeouts), or one byte now and then */
    CHECK(drip(5 * S, -1, false, 600) == 10);
    CHECK(drip(5 * S, -1, true, 600) == 10);
    int d = drip(4 * S, 1, false, 600);
    CHECK(d >= 10 && d <= 14);
    /* endless fast upload without a session: cut at 20 s; firmware update at a modest rate: never cut */
    d = drip(50000, 1400, false, 600);
    CHECK(d >= 20 && d <= 21);
    CHECK(drip(50000, 1400, true, 600) == -1);

    /* long_ok given before the first call on a new connection (export) is kept */
    io_guard_t e;
    io_guard_reset(&e, 7);
    e.long_ok = true;
    bool kept = true;
    for (int64_t x = S; x < 100 * S; x += 50100) {
        kept = kept && io_guard_before(&e, 7, x);
        io_guard_after(&e, x, x + 50000, 1400);
    }
    CHECK(kept);

    /* a normal connection used again and again is never cut */
    io_guard_t g;
    io_guard_reset(&g, 5);
    int64_t t = S;
    bool ok = true;
    for (int i = 0; i < 1000; i++) {
        ok = ok && io_guard_before(&g, 5, t);
        io_guard_after(&g, t, t + 1000, 400);
        t += S;
    }
    CHECK(ok);

    /* once dropped, a pause does not revive it, a new connection does */
    io_guard_reset(&g, 5);
    CHECK(io_guard_before(&g, 5, t));
    io_guard_after(&g, t, t + 11 * S, -1);
    t += 11 * S;
    CHECK(!io_guard_before(&g, 5, t));
    CHECK(!io_guard_before(&g, 5, t + 5 * S));
    io_guard_reset(&g, 5);
    CHECK(io_guard_before(&g, 5, t + 5 * S));
    CHECK(io_guard_before(&g, 6, t + 5 * S));

    /* flood from one address: burst then 10/s, without any effect on another one */
    static rate_table_t r;
    uint8_t bad[16] = {1}, good[16] = {2};
    int passed = 0;
    bool good_ok = true;
    for (int i = 0; i < 10000; i++) {               /* 1000 requests/s during 10 s */
        int64_t x = S + i * 1000LL;
        passed += rate_take(&r, bad, 1, x);
        if (i % 1000 == 0) good_ok = good_ok && rate_take(&r, good, 10, x);
    }
    CHECK(passed >= 218 && passed <= 220);
    CHECK(good_ok);
    /* dashboard opened twice in a row, then the admin page left open for an hour */
    uint8_t user[16] = {3};
    bool user_ok = true;
    int64_t x = 100 * S;
    for (int i = 0; i < 2; i++, x += S) user_ok = user_ok && rate_take(&r, user, 55, x);
    for (int i = 0; i < 3600; i++, x += S) user_ok = user_ok && rate_take(&r, user, 3, x);
    CHECK(user_ok);
    /* more addresses than slots: the least recent one is replaced */
    for (int i = 10; i < 60; i++) { uint8_t a[16] = {(uint8_t)i}; CHECK(rate_take(&r, a, 1, x + i)); }

    CHECK(web_same_origin("http://192.168.1.114", "192.168.1.114"));
    CHECK(web_same_origin("http://Linky-Eau.local:8080", "linky-eau.local:8080"));
    CHECK(!web_same_origin("http://evil.example", "192.168.1.114"));
    CHECK(!web_same_origin("http://192.168.1.114.evil.example", "192.168.1.114"));
    CHECK(!web_same_origin("null", "192.168.1.114"));
    CHECK(!web_same_origin("http://", ""));
}
