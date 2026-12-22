# Canopy firmware for the M5Stack NanoC6 (ESP32-C6). ESP-IDF v6.1.1, see FW/DECISIONS.md ADR-001.
cmake_minimum_required(VERSION 3.22)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(canopy)

# The core dump code logs through esp_rom_printf and checks only the compile-time
# level, so CONFIG_LOG_MAXIMUM_LEVEL_DEBUG (task 1.10) would print its debug
# lines on every read. Keep it at info (3 = ESP_LOG_INFO).
idf_component_get_property(coredump_lib espcoredump COMPONENT_LIB)
target_compile_definitions(${coredump_lib} PRIVATE LOG_LOCAL_LEVEL=3)
