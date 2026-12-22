idf_component_register(
    SRCS "web_server.c" "auth.c" "sha256.c" "sysinfo.c" "web_guard.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_http_server
    PRIV_REQUIRES health app_core history metering net_eth mqtt_pub state_json espressif__cjson
                  nvs_flash app_update esp_app_format esp_timer esp_system heap
                  bootloader_support esp_partition)

# Gzip the web UI at build time and embed it in the firmware (OTA updates the UI too).
set(WEB_SRC_DIR "${CMAKE_CURRENT_LIST_DIR}/../../web")
set(GZIP_TOOL "${CMAKE_CURRENT_LIST_DIR}/../../tools/gzip_asset.py")
idf_build_get_property(python PYTHON)
foreach(f index.html admin.html app.css app.js admin.js manifest.webmanifest sw.js
          icon.svg icon-192.png icon-512.png icon-maskable.png apple-touch-icon.png)
    set(src "${WEB_SRC_DIR}/${f}")
    set(gz "${CMAKE_CURRENT_BINARY_DIR}/${f}.gz")
    add_custom_command(
        OUTPUT "${gz}"
        COMMAND ${python} "${GZIP_TOOL}" "${src}" "${gz}"
        DEPENDS "${src}" "${GZIP_TOOL}"
        VERBATIM)
    target_add_binary_data(${COMPONENT_LIB} "${gz}" BINARY DEPENDS "${gz}")
endforeach()
