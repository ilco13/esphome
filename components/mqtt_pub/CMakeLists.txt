idf_component_register(
    SRCS "mqtt_pub.c"
    INCLUDE_DIRS "include"
    REQUIRES app_core history net_eth
    PRIV_REQUIRES state_json espressif__mqtt espressif__cjson esp_timer esp_app_format nvs_flash mbedtls)
