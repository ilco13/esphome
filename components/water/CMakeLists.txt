# Pure C water logic (also built by test/host). Hot functions go to IRAM on target.
idf_component_register(SRCS "temp_logic.c" "water_logic.c" INCLUDE_DIRS "include")
