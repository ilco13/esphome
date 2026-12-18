idf_component_register(
    SRCS "history.c" "history_sd.c" "history_fix.c"
    INCLUDE_DIRS "include"
    REQUIRES app_core esp_partition
    PRIV_REQUIRES nvs_flash fatfs sdmmc esp_driver_sdmmc esp_rom heap)
