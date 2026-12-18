#pragma once
#include "cJSON.h"
/* CPU load sampler (core 0, every 2 s) and system metrics for /api/admin/system */
void sysinfo_start(void);
cJSON *sysinfo_json(void);
