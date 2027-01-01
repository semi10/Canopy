/* Commands, results and Settings (see ble_command.h). Pure logic. */
#include "ble_command.h"

#include <string.h>

#include "ble_status.h"

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

ble_code_t ble_command_decode(const uint8_t *b, size_t len, ble_command_t *out)
{
    memset(out, 0, sizeof *out);
    out->number = b[1];
    out->op = b[2];
    if (b[0] != BLE_PROTO_VERSION) {
        return BLE_CODE_VERSION;
    }
    const uint8_t *p = b + BLE_COMMAND_MIN_LEN;
    size_t n = len - BLE_COMMAND_MIN_LEN;
    switch (out->op) {
    case BLE_OP_SET_TIME:
        if (n < 4) {
            return BLE_CODE_MALFORMED;
        }
        out->unix_s = get16(p) | (uint32_t)get16(p + 2) << 16;
        return BLE_CODE_OK;
    case BLE_OP_CALIBRATE:
        if (n < 1 || p[0] > 1) {
            return BLE_CODE_MALFORMED;
        }
        out->cal_wet = p[0];
        return BLE_CODE_OK;
    case BLE_OP_CHANGE_SETTINGS:
        if (n < 10 || p[0] >> BLE_CHANGEABLE) {
            return BLE_CODE_MALFORMED;
        }
        out->mask = p[0];
        out->value[0] = p[1];        /* automatic watering */
        out->value[1] = p[2];        /* critical level */
        out->value[5] = p[3];        /* waterings per day */
        out->value[2] = get16(p + 4); /* amount */
        out->value[3] = get16(p + 6); /* flow rate */
        out->value[4] = get16(p + 8); /* soak delay */
        return BLE_CODE_OK;
    case BLE_OP_AC:
        if (n < 4 || p[0] > BLE_AC_SWITCH || p[1] < 1 || p[1] > 5 || p[2] < 16 || p[2] > 30 ||
            p[3] > 3) {
            return BLE_CODE_MALFORMED;
        }
        out->ac_power = p[0];
        out->ac_mode = p[1];
        out->ac_temp_c = p[2];
        out->ac_fan = p[3];
        return BLE_CODE_OK;
    case BLE_OP_ACK:
    case BLE_OP_WATER:
    case BLE_OP_STOP:
    case BLE_OP_CLEAR_RESET:
    case BLE_OP_LOG_REFORMAT:
    case BLE_OP_FLOW_RUN:
        return BLE_CODE_OK;
    default:
        return BLE_CODE_UNKNOWN_OP;
    }
}

void ble_result_encode(uint8_t number, uint8_t op, ble_code_t code, uint8_t setting,
                       uint16_t limit, uint8_t out[BLE_RESULT_LEN])
{
    memset(out, 0, BLE_RESULT_LEN);
    out[0] = BLE_PROTO_VERSION;
    out[1] = number;
    out[2] = op;
    out[3] = (uint8_t)code;
    out[4] = setting;
    put16(out + 6, limit);
}

void ble_settings_encode(const uint16_t v[BLE_SETTINGS_COUNT], uint8_t out[BLE_SETTINGS_LEN])
{
    out[0] = BLE_PROTO_VERSION;
    out[1] = (uint8_t)v[0];
    out[2] = (uint8_t)v[1];
    out[3] = (uint8_t)v[5];
    put16(out + 4, v[2]);
    put16(out + 6, v[3]);
    put16(out + 8, v[4]);
    put16(out + 10, v[6]);
    put16(out + 12, v[7]);
}
