/*
 * Result codes (System/PROTOCOL.md v1, Codes): why something was refused, the same in
 * the firmware and over BLE. The numbers never change. No ESP-IDF headers.
 */
#pragma once

typedef enum {
    BLE_CODE_OK = 0,             /* done, or started */
    BLE_CODE_UNKNOWN_OP = 1,
    BLE_CODE_MALFORMED = 2,
    BLE_CODE_VERSION = 3,
    BLE_CODE_PUMP_RUNNING = 4,
    BLE_CODE_PUMP_NOT_RUNNING = 5,
    BLE_CODE_NO_FAULT = 6,
    BLE_CODE_NO_AMOUNT = 7,
    BLE_CODE_SETTING_RANGE = 8,
    BLE_CODE_RUN_TOO_LONG = 9,
    BLE_CODE_TIME_TOO_EARLY = 10,
    BLE_CODE_CAL_RUNNING = 11,
    BLE_CODE_CAL_SPREAD = 12,
    BLE_CODE_CAL_RANGE = 13,
    BLE_CODE_CAL_ORDER = 14,
    BLE_CODE_CAL_READ = 15,
    BLE_CODE_LOG_AVAILABLE = 16,
    BLE_CODE_LOG_UNAVAILABLE = 17,
    BLE_CODE_FLASH = 18,
    BLE_CODE_LOG_REPLACED = 19,
    BLE_CODE_PUMP_FAILED = 20,
    BLE_CODE_BUSY = 21,
    BLE_CODE_IR = 22,
} ble_code_t;
