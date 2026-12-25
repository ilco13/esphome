idf_component_register(
    SRCS "history.c" "history_sd.c" "history_fix.c" "history_resume.c"
    INCLUDE_DIRS "include"
    REQUIRES app_core esp_partition
    PRIV_REQUIRES water nvs_flash fatfs sdmmc esp_driver_sdmmc esp_driver_sdspi esp_driver_spi esp_rom heap)
