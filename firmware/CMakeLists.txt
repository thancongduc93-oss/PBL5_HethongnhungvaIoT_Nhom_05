# BeatBox Smart Light - ESP32-C3 Firmware
cmake_minimum_required(VERSION 3.16)

add_compile_options(-fdiagnostics-color=always)

set(PROJECT_VER "2.0.1")

# Common application components
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/components/light_driver
                        ${CMAKE_CURRENT_LIST_DIR}/components/button
                        ${CMAKE_CURRENT_LIST_DIR}/components/app_storage
                        )

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(beatbox_smart_light)

