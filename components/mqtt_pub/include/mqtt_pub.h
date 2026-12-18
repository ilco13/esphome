#pragma once
#include <stdbool.h>
#include "esp_err.h"
/* Plain JSON MQTT publisher (core 0). Topics: see docs/mqtt.md */
esp_err_t mqtt_pub_start(void);
bool mqtt_pub_connected(void);
