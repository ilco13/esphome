#include "temp_logic.h"

static uint8_t crc8(const uint8_t *p, int n)      /* Dallas / Maxim, reflected 0x31 */
{
    uint8_t c = 0;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (uint8_t)((c & 1) ? (c >> 1) ^ 0x8C : c >> 1);
    }
    return c;
}

bool ds18b20_decode(const uint8_t sp[9], float *celsius)
{
    if (crc8(sp, 8) != sp[8]) return false;
    if ((sp[4] & 0x9F) != 0x1F) return false;     /* also rejects a line stuck low (all zero, CRC 0) */
    int16_t raw = (int16_t)((uint16_t)sp[1] << 8 | sp[0]);
    if (raw == 0x0550) return false;
    float t = (float)raw / 16.0f;
    if (t < -55.0f || t > 125.0f) return false;
    *celsius = t;
    return true;
}

int frost_step(int level, float celsius, uint16_t warn_x10, uint16_t alarm_x10)
{
    float warn = (float)warn_x10 / 10.0f, alarm = (float)alarm_x10 / 10.0f;
    if (celsius <= alarm || (level == FROST_ALARM && celsius < alarm + 0.5f)) return FROST_ALARM;
    if (celsius <= warn || (level != FROST_NONE && celsius < warn + 0.5f)) return FROST_WARN;
    return FROST_NONE;
}

uint8_t temp_pack(float celsius)
{
    if (celsius < -40.0f) celsius = -40.0f;
    if (celsius > 87.0f) celsius = 87.0f;
    return (uint8_t)((int)((celsius + 40.0f) * 2.0f + 0.5f) + 1);
}

bool temp_unpack(uint8_t packed, int *celsius_x10)
{
    if (!packed) return false;
    *celsius_x10 = ((int)packed - 1) * 5 - 400;
    return true;
}
