idf_component_register(
    SRCS "state_json.c"
    INCLUDE_DIRS "include"
    REQUIRES app_core history espressif__cjson)
