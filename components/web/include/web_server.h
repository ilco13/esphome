#pragma once
#include "esp_err.h"
/* Web UI + JSON API + WebSocket, pinned to core 0. */
esp_err_t web_server_start(void);
