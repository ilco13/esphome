#include <string.h>
#include "test.h"
#include "temp_logic.h"

static uint8_t crc(const uint8_t *p, int n)
{
    uint8_t c = 0;
    while (n--) {
        uint8_t b = *p++;
        for (int i = 0; i < 8; i++, b >>= 1) {
            uint8_t mix = (c ^ b) & 1;
            c >>= 1;
            if (mix) c ^= 0x8C;
        }
    }
    return c;
}

static void sp_make(uint8_t sp[9], int raw)
{
    const uint8_t base[9] = {(uint8_t)raw, (uint8_t)(raw >> 8), 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10, 0};
    memcpy(sp, base, 9);
    sp[8] = crc(sp, 8);
}

static void test_decode(void)
{
    uint8_t sp[9];
    float t = 0;
    /* values from the DS18B20 datasheet table */
    sp_make(sp, 0x0191); CHECK(ds18b20_decode(sp, &t)); CHECK(t == 25.0625f);
    sp_make(sp, 0x0000); CHECK(ds18b20_decode(sp, &t)); CHECK(t == 0.0f);
    sp_make(sp, 0xFFF8); CHECK(ds18b20_decode(sp, &t)); CHECK(t == -0.5f);
    sp_make(sp, 0xFF5E); CHECK(ds18b20_decode(sp, &t)); CHECK(t == -10.125f);
    /* real scratchpad with a known CRC (Maxim application note 27 style check) */
    const uint8_t real[9] = {0x50, 0x05, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10, 0x1C};
    CHECK_EQ(crc(real, 8), 0x1C);
    CHECK(!ds18b20_decode(real, &t));               /* 85 C power-on value */
    memset(sp, 0, 9);    CHECK(!ds18b20_decode(sp, &t));   /* line stuck low */
    memset(sp, 0xFF, 9); CHECK(!ds18b20_decode(sp, &t));   /* no sensor */
    for (int b = 0; b < 72; b++) {                  /* every single-bit error is caught */
        sp_make(sp, 0x0191);
        sp[b / 8] ^= (uint8_t)(1u << (b % 8));
        CHECK(!ds18b20_decode(sp, &t));
    }
}

static void test_frost(void)
{
    int l = FROST_NONE;
    l = frost_step(l, 5.0f, 30, 10); CHECK_EQ(l, FROST_NONE);
    l = frost_step(l, 3.0f, 30, 10); CHECK_EQ(l, FROST_WARN);
    l = frost_step(l, 3.4f, 30, 10); CHECK_EQ(l, FROST_WARN);    /* hysteresis */
    l = frost_step(l, 3.5f, 30, 10); CHECK_EQ(l, FROST_NONE);
    l = frost_step(l, 0.9f, 30, 10); CHECK_EQ(l, FROST_ALARM);   /* straight to alarm */
    l = frost_step(l, 1.4f, 30, 10); CHECK_EQ(l, FROST_ALARM);
    l = frost_step(l, 1.5f, 30, 10); CHECK_EQ(l, FROST_WARN);
    l = frost_step(l, -12.f, 30, 10); CHECK_EQ(l, FROST_ALARM);
    l = frost_step(l, 9.0f, 30, 10); CHECK_EQ(l, FROST_NONE);
    CHECK_EQ(frost_step(FROST_NONE, 0.0f, 0, 0), FROST_ALARM);
}

static void test_pack(void)
{
    int v = 123;
    CHECK(!temp_unpack(0, &v));
    CHECK_EQ(v, 123);
    for (int x = -400; x <= 870; x++) {
        uint8_t p = temp_pack((float)x / 10.0f);
        CHECK(p != 0 && temp_unpack(p, &v));
        CHECK(v - x <= 3 && x - v <= 3);
    }
    CHECK(temp_unpack(temp_pack(-80.f), &v)); CHECK_EQ(v, -400);
    CHECK(temp_unpack(temp_pack(120.f), &v)); CHECK_EQ(v, 870);
}

void run_temp_tests(void)
{
    RUN(test_decode);
    RUN(test_frost);
    RUN(test_pack);
}
