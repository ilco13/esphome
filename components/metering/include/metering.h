#pragma once
/*
 * Metering side (core 1): Linky TIC reader and water pulse counter.
 * Everything that may run while the flash cache is disabled (pulse sampling
 * ISR, UART ISR) lives in IRAM, so no pulse and no byte is lost during flash
 * writes done by the other core.
 */
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define METERING_CORE 1

esp_err_t tic_reader_start(void);

esp_err_t water_meter_start(void);
/* Optional DS18B20 on the pipe (core 0, low priority). */
esp_err_t temp_sensor_start(void);
/* Manual correction of the index (litres), logged and persisted. */
esp_err_t water_meter_set_index(uint64_t new_index_l);
/* Acknowledge (clear) latched leak alarms. */
void water_meter_ack_leak(void);
/* Persist the index now (before reboot / OTA). */
esp_err_t water_meter_save_now(void);

#ifdef __cplusplus
}
#endif
