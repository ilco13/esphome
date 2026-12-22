idf_component_register(
    SRCS "app_main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES app_core metering net_eth history web mqtt_pub status_led health esp_app_format
                  nvs_flash app_update esp_driver_gpio esp_timer)
