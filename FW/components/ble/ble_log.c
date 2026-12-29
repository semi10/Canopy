/* Log transfer messages (see ble_log.h). Pure logic. */
#include "ble_log.h"

#include <string.h>

#include "ble_status.h"

#define ATT_HEADER 3 /* of a notification */

static uint32_t get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

ble_code_t ble_log_request_decode(const uint8_t *b, size_t len, ble_log_request_t *out)
{
    memset(out, 0, sizeof *out);
    out->number = b[1];
    out->op = b[2];
    if (b[0] != BLE_PROTO_VERSION) {
        return BLE_CODE_VERSION;
    }
    if (out->op == BLE_LOG_CANCEL) {
        return BLE_CODE_OK;
    }
    if (out->op != BLE_LOG_FETCH) {
        return BLE_CODE_UNKNOWN_OP;
    }
    if (len < BLE_LOG_REQUEST_LEN) {
        return BLE_CODE_MALFORMED;
    }
    out->from = get32(b + 4);
    out->count = get32(b + 8);
    return BLE_CODE_OK;
}

int ble_log_batch_size(uint16_t mtu)
{
    int n = ((int)mtu - ATT_HEADER - BLE_LOG_BATCH_HEADER) / BLE_LOG_REC_SIZE;
    return n < 1 ? 1 : n > BLE_LOG_BATCH_MAX ? BLE_LOG_BATCH_MAX : n;
}

void ble_log_batch_header(uint8_t number, uint8_t n, uint8_t out[BLE_LOG_BATCH_HEADER])
{
    out[0] = BLE_PROTO_VERSION;
    out[1] = number;
    out[2] = 0;
    out[3] = n;
}

void ble_log_end_encode(uint8_t number, ble_code_t code, uint32_t sent, uint32_t newest,
                        uint8_t out[BLE_LOG_END_LEN])
{
    out[0] = BLE_PROTO_VERSION;
    out[1] = number;
    out[2] = 1;
    out[3] = (uint8_t)code;
    put32(out + 4, sent);
    put32(out + 8, newest);
}
