idf_component_register(
    SRCS "health.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES metering net_eth app_update esp_app_format bootloader_support espcoredump spi_flash lwip)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u app_variant")
