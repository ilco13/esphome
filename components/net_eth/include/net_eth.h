#pragma once
#include <stdbool.h>
#include "esp_err.h"

/* Ethernet (P4: IP101 PHY on the internal EMAC; S3: W5500 on SPI), DHCP/static IP, SNTP, mDNS. */
esp_err_t net_eth_start(void);
bool net_is_up(void);
bool net_time_valid(void);
/* "a.b.c.d" of the current address, or "" */
void net_get_ip(char *buf, int len);
void net_get_mac(char *buf, int len);
