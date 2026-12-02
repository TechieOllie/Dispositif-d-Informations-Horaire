cmake_minimum_required(VERSION 3.16)

# Wi-Fi credentials and other per-device settings live in an untracked
# sdkconfig.defaults.local (see sdkconfig.defaults.local.example), layered on
# top of the committed defaults. Only read when sdkconfig doesn't exist yet,
# so after changing it run `idf.py fullclean` or delete sdkconfig.
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.local")
    list(APPEND SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.local")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(whathere-when)
