idf_component_register(
    SRCS "app_config.c" "meter_state.c" "water_store.c"
    INCLUDE_DIRS "include"
    REQUIRES tic water nvs_flash esp_timer cjson freertos)
