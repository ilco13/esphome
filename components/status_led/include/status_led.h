#pragma once
#include "esp_err.h"
/* SK6805 RGB LED on the EthTInfo shield (on the S3 with perfboard v1, the on-board LED shares its pin):
 *   green flash = TIC frame, blue flash = water pulse,
 *   orange blink = Linky lost / no network, red blink = leak, tamper or frost alarm.
 * Setting led_mode: everything, only the orange and red blinks, or always dark. */
esp_err_t status_led_start(void);
