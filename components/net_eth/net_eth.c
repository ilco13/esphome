#include "net_eth.h"
#include <string.h>
#include <time.h>
#include "app_config.h"
#include "esp_eth.h"
#include "esp_eth_mac_esp.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_event.h"
#include "esp_log.h"
#include "lwip/ip4_addr.h"
#include "mdns.h"

static const char *TAG = "net";
static esp_netif_t *s_netif;
static esp_eth_handle_t s_eth;
static volatile bool s_up;
static uint8_t s_mac[6];

bool net_is_up(void) { return s_up; }
bool net_time_valid(void) { return time(NULL) > 1700000000; }

void net_get_ip(char *buf, int len)
{
    esp_netif_ip_info_t ip;
    buf[0] = 0;
    if (s_up && esp_netif_get_ip_info(s_netif, &ip) == ESP_OK) {
        snprintf(buf, (size_t)len, IPSTR, IP2STR(&ip.ip));
    }
}

void net_get_mac(char *buf, int len)
{
    snprintf(buf, (size_t)len, "%02x:%02x:%02x:%02x:%02x:%02x",
             s_mac[0], s_mac[1], s_mac[2], s_mac[3], s_mac[4], s_mac[5]);
}

static void on_eth(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    switch (id) {
    case ETHERNET_EVENT_CONNECTED:
        ESP_LOGI(TAG, "link up");
        break;
    case ETHERNET_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "link down");
        s_up = false;
        break;
    default:
        break;
    }
}

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
    ESP_LOGI(TAG, "got IP " IPSTR " gw " IPSTR, IP2STR(&e->ip_info.ip), IP2STR(&e->ip_info.gw));
    s_up = true;
}

static void apply_static_ip(const app_config_t *c)
{
    esp_netif_ip_info_t ip = {0};
    if (!ip4addr_aton(c->ip, (ip4_addr_t *)&ip.ip) ||
        !ip4addr_aton(c->netmask, (ip4_addr_t *)&ip.netmask) ||
        !ip4addr_aton(c->gateway, (ip4_addr_t *)&ip.gw)) {
        ESP_LOGE(TAG, "invalid static IP settings, falling back to DHCP");
        return;
    }
    esp_netif_dhcpc_stop(s_netif);
    ESP_ERROR_CHECK(esp_netif_set_ip_info(s_netif, &ip));
    if (c->dns[0]) {
        esp_netif_dns_info_t dns = {0};
        if (ip4addr_aton(c->dns, (ip4_addr_t *)&dns.ip.u_addr.ip4)) {
            dns.ip.type = ESP_IPADDR_TYPE_V4;
            esp_netif_set_dns_info(s_netif, ESP_NETIF_DNS_MAIN, &dns);
        }
    }
}

esp_err_t net_eth_start(void)
{
    app_config_t cfg;
    app_config_get(&cfg);

    ESP_ERROR_CHECK(esp_netif_init());
    esp_err_t err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    esp_netif_config_t ncfg = ESP_NETIF_DEFAULT_ETH();
    s_netif = esp_netif_new(&ncfg);
    esp_netif_set_hostname(s_netif, cfg.hostname);

    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac = ETH_ESP32_EMAC_DEFAULT_CONFIG();   /* P4: RMII pins 28-30,34,35,49,50 */
    emac.smi_gpio.mdc_num = CONFIG_APP_ETH_MDC_GPIO;
    emac.smi_gpio.mdio_num = CONFIG_APP_ETH_MDIO_GPIO;
    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac, &mac_config);

    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.phy_addr = CONFIG_APP_ETH_PHY_ADDR;
    phy_config.reset_gpio_num = CONFIG_APP_ETH_PHY_RST_GPIO;
    esp_eth_phy_t *phy = esp_eth_phy_new_generic(&phy_config);   /* IP101GRI is IEEE 802.3 compliant */

    esp_eth_config_t ecfg = ETH_DEFAULT_CONFIG(mac, phy);
    ESP_ERROR_CHECK(esp_eth_driver_install(&ecfg, &s_eth));
    esp_eth_ioctl(s_eth, ETH_CMD_G_MAC_ADDR, s_mac);
    ESP_ERROR_CHECK(esp_netif_attach(s_netif, esp_eth_new_netif_glue(s_eth)));

    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, on_eth, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_ip, NULL));

    if (!cfg.dhcp) apply_static_ip(&cfg);
    ESP_ERROR_CHECK(esp_eth_start(s_eth));

    /* SNTP + timezone */
    setenv("TZ", cfg.tz, 1);
    tzset();
    esp_sntp_config_t sc = ESP_NETIF_SNTP_DEFAULT_CONFIG(cfg.ntp_server);
    esp_netif_sntp_init(&sc);

    /* mDNS: http://<hostname>.local */
    if (mdns_init() == ESP_OK) {
        mdns_hostname_set(cfg.hostname);
        mdns_instance_name_set("Linky + compteur d'eau");
        mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    }
    return ESP_OK;
}
