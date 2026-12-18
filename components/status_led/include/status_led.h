#pragma once
#include "esp_err.h"
/* SK6805 RGB LED on the EthTInfo shield:
 *   green flash = TIC frame, blue flash = water pulse,
 *   orange blink = Linky lost / no network, red blink = leak or tamper alarm. */
esp_err_t status_led_start(void);
