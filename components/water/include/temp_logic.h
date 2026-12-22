#pragma once
/*
 * Pipe temperature (DS18B20): pure logic, tested on the host.
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { FROST_NONE = 0, FROST_WARN = 1, FROST_ALARM = 2 };

/* Decodes the 9-byte scratchpad. False if the CRC is wrong, if it cannot be a
 * DS18B20 answer, or for 85.0 C (power-on value: no conversion was done). */
bool ds18b20_decode(const uint8_t sp[9], float *celsius);

/* New frost level. A level is entered at or below its threshold and left
 * 0.5 C above it, so a value hovering around it does not toggle the alarm. */
int frost_step(int level, float celsius, uint16_t warn_x10, uint16_t alarm_x10);

/* History records only have one spare byte: 0 = no value (all older records),
 * 1..255 = -40.0 .. +87.0 C in steps of 0.5 C. */
uint8_t temp_pack(float celsius);
bool temp_unpack(uint8_t packed, int *celsius_x10);

#ifdef __cplusplus
}
#endif
