cmake_minimum_required(VERSION 3.22)

# Version shown in the UI: version.txt + commit, "+" when built from modified files (tools/build.sh passes APP_GIT).
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/version.txt" APP_BASE_VERSION LIMIT_COUNT 1)
if(NOT APP_GIT)
    execute_process(COMMAND git describe --always --exclude=* --abbrev=7 --dirty=+
        WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}" OUTPUT_VARIABLE APP_GIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
set(PROJECT_VER "${APP_BASE_VERSION}")
if(APP_GIT)
    set(PROJECT_VER "${APP_BASE_VERSION}-${APP_GIT}")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# one lock file per chip, so that both boards can be built from the same tree
idf_build_set_property(DEPENDENCIES_LOCK "dependencies.lock.${IDF_TARGET}")
project(linky_eau)
