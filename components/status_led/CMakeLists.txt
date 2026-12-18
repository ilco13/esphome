idf_component_register(
    SRCS "status_led.c"
    INCLUDE_DIRS "include"
    REQUIRES app_core net_eth
    PRIV_REQUIRES espressif__led_strip)
