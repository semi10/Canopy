# PC unit tests for the FW's pure-logic modules (FW ADR-005).
# Built with the PC's own compiler; Unity comes from the pinned ESP-IDF tree.
#   cmake -S FW/test/host -B FW/test/host/build && cmake --build FW/test/host/build
#   ctest --test-dir FW/test/host/build --output-on-failure
# or simply: FW/test/host/run
cmake_minimum_required(VERSION 3.22)
project(canopy_host_tests C)

if(DEFINED ENV{IDF_PATH})
    set(IDF_PATH $ENV{IDF_PATH})
else()
    set(IDF_PATH $ENV{HOME}/esp/esp-idf-v6.1.1)
endif()
set(UNITY_SRC ${IDF_PATH}/components/unity/unity/src)
if(NOT EXISTS ${UNITY_SRC}/unity.c)
    message(FATAL_ERROR "Unity not found in ${UNITY_SRC}: set IDF_PATH to ESP-IDF v6.1.1")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(SANITIZE -fsanitize=address,undefined -fno-omit-frame-pointer)

add_library(unity STATIC ${UNITY_SRC}/unity.c)
target_include_directories(unity PUBLIC ${UNITY_SRC})

enable_testing()

# canopy_test(<name> <test source> <module sources...>)
function(canopy_test name)
    add_executable(${name} ${ARGN})
    target_compile_options(${name} PRIVATE -O1 -Wall -Wextra -Werror ${SANITIZE})
    target_link_options(${name} PRIVATE ${SANITIZE})
    target_link_libraries(${name} PRIVATE unity)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

canopy_test(test_gesture test_gesture.c ${FW}/components/button/gesture.c)
target_include_directories(test_gesture PRIVATE ${FW}/components/button/include)

canopy_test(test_led_color test_led_color.c ${FW}/components/leds/led_color.c)
target_include_directories(test_led_color PRIVATE ${FW}/components/leds/include)

canopy_test(test_ir_codec test_ir_codec.c ${FW}/components/ir/ir_codec.c)
target_include_directories(test_ir_codec PRIVATE ${FW}/components/ir/include)

canopy_test(test_ir_electra test_ir_electra.c ${FW}/components/ir/ir_electra.c)
target_include_directories(test_ir_electra PRIVATE ${FW}/components/ir/include)

canopy_test(test_mv_filter test_mv_filter.c ${FW}/components/moisture/mv_filter.c)
target_include_directories(test_mv_filter PRIVATE ${FW}/components/moisture/include)

canopy_test(test_moisture_cal test_moisture_cal.c ${FW}/components/moisture/moisture_cal.c)
target_include_directories(test_moisture_cal PRIVATE ${FW}/components/moisture/include)

canopy_test(test_settings_rules test_settings_rules.c ${FW}/components/settings/settings_rules.c
            ${FW}/components/moisture/moisture_cal.c)
target_include_directories(test_settings_rules PRIVATE ${FW}/components/settings/include
                           ${FW}/components/moisture/include ${FW}/components/pump/include)

canopy_test(test_watering test_watering.c ${FW}/components/watering/watering.c
            ${FW}/components/settings/settings_rules.c ${FW}/components/moisture/moisture_cal.c)
target_include_directories(test_watering PRIVATE ${FW}/components/watering/include
                           ${FW}/components/settings/include ${FW}/components/moisture/include
                           ${FW}/components/pump/include)

canopy_test(test_flashlog test_flashlog.c ${FW}/components/flashlog/flashlog_record.c
            ${FW}/components/flashlog/flashlog_ring.c)
target_include_directories(test_flashlog PRIVATE ${FW}/components/flashlog/include)

canopy_test(test_clock test_clock.c ${FW}/components/clock/clock_rule.c)
target_include_directories(test_clock PRIVATE ${FW}/components/clock/include)

canopy_test(test_watering_record test_watering_record.c ${FW}/components/watering/watering_record.c)
target_include_directories(test_watering_record PRIVATE ${FW}/components/watering/include
                           ${FW}/components/flashlog/include ${FW}/components/settings/include
                           ${FW}/components/moisture/include ${FW}/components/pump/include)

canopy_test(test_ble_status test_ble_status.c ${FW}/components/ble/ble_status.c)
target_include_directories(test_ble_status PRIVATE ${FW}/components/ble/include)

canopy_test(test_ble_command test_ble_command.c ${FW}/components/ble/ble_command.c)
target_include_directories(test_ble_command PRIVATE ${FW}/components/ble/include)

canopy_test(test_ble_log test_ble_log.c ${FW}/components/ble/ble_log.c
            ${FW}/components/flashlog/flashlog_record.c)
target_include_directories(test_ble_log PRIVATE ${FW}/components/ble/include
                           ${FW}/components/flashlog/include)

canopy_test(test_bond_list test_bond_list.c ${FW}/components/ble/bond_list.c)
target_include_directories(test_bond_list PRIVATE ${FW}/components/ble/include)
