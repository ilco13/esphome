#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
/* Plain JSON MQTT publisher (core 0): <base>/linky, <base>/eau, <base>/alarm,
 * <base>/status, <base>/info. See docs/mqtt.md */
esp_err_t mqtt_pub_start(void);
bool mqtt_pub_connected(void);
/* Tries a connection with these settings (empty pass: the stored one), up to 7 s.
 * Writes a French message for the user; returns true on success. */
bool mqtt_pub_test(const char *uri, const char *user, const char *pass, char *msg, size_t msz);
