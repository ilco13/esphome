idf_component_register(
    SRCS "history.c" "history_sd.c"
    INCLUDE_DIRS "include"
    REQUIRES app_core esp_partition
    PRIV_REQUIRES fatfs sdmmc esp_driver_sdmmc esp_rom heap)
