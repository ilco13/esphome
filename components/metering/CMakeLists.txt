idf_component_register(
    SRCS "temp_sensor.c" "tic_reader.c" "water_meter.c"
    INCLUDE_DIRS "include"
    REQUIRES app_core tic water esp_driver_uart esp_driver_gptimer esp_driver_gpio esp_timer esp_hal_gpio
    PRIV_REQUIRES esp_system espressif__onewire_bus)
