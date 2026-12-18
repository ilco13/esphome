idf_component_register(
    SRCS "net_eth.c"
    INCLUDE_DIRS "include"
    REQUIRES app_core esp_eth esp_netif esp_event lwip
    PRIV_REQUIRES espressif__mdns)
