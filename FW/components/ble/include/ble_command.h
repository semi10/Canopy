/*
 * Commands, their results, and the Settings message (System/PROTOCOL.md v1). Pure
 * logic, no ESP-IDF headers (FW ADR-005): the PC tests share their example messages
 * with the Host's.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ble_codes.h"

#define BLE_COMMAND_MIN_LEN 3  /* version, number, operation */
#define BLE_COMMAND_MAX_LEN 32 /* what the C6 looks at: a longer one is cut */
#define BLE_RESULT_LEN 8
#define BLE_SETTINGS_LEN 14
#define BLE_NO_SETTING 255

typedef enum {
    BLE_OP_SET_TIME = 1,
    BLE_OP_ACK = 2,
    BLE_OP_WATER = 3,
    BLE_OP_STOP = 4,
    BLE_OP_CALIBRATE = 5,
    BLE_OP_CHANGE_SETTINGS = 6,
    BLE_OP_CLEAR_RESET = 7,
    BLE_OP_LOG_REFORMAT = 8,
    BLE_OP_FLOW_RUN = 9,
    BLE_OP_AC = 10,
} ble_op_t;

/* AC command: what to do about the power. */
typedef enum {
    BLE_AC_OFF = 0,
    BLE_AC_KEEP = 1,
    BLE_AC_SWITCH = 2, /* off to on, on to off */
} ble_ac_power_t;

/* Setting ids 0-5 can be changed by command; 6 and 7 are the calibration points. */
#define BLE_CHANGEABLE 6
#define BLE_SETTINGS_COUNT 8

typedef struct {
    uint8_t number, op;
    uint32_t unix_s;                /* set time */
    uint8_t cal_wet;                /* calibrate */
    uint8_t mask;                   /* change settings: a bit per setting id */
    uint16_t value[BLE_CHANGEABLE]; /* by setting id */
    uint8_t ac_power, ac_mode, ac_temp_c, ac_fan; /* AC: see PROTOCOL.md */
} ble_command_t;

/* b holds at least BLE_COMMAND_MIN_LEN bytes; number and op are always filled in, so
 * a refusal can be answered. */
ble_code_t ble_command_decode(const uint8_t *b, size_t len, ble_command_t *out);

/* setting: the id refused, or BLE_NO_SETTING. limit: 0 = none. */
void ble_result_encode(uint8_t number, uint8_t op, ble_code_t code, uint8_t setting,
                       uint16_t limit, uint8_t out[BLE_RESULT_LEN]);

/* v by setting id. */
void ble_settings_encode(const uint16_t v[BLE_SETTINGS_COUNT], uint8_t out[BLE_SETTINGS_LEN]);
