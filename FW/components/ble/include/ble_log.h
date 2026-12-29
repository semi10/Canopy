/*
 * Log transfer messages (System/PROTOCOL.md v1, Log transfer). Pure logic, no ESP-IDF
 * headers (FW ADR-005): the PC tests share their example messages with the Host's.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ble_codes.h"

#define BLE_LOG_REQUEST_MIN_LEN 3 /* version, number, operation */
#define BLE_LOG_REQUEST_LEN 12
#define BLE_LOG_BATCH_HEADER 4
#define BLE_LOG_END_LEN 12
#define BLE_LOG_REC_SIZE 16
#define BLE_LOG_BATCH_MAX 15 /* records in one notification at the largest MTU, 256 */

typedef enum { BLE_LOG_FETCH = 1, BLE_LOG_CANCEL = 2 } ble_log_op_t;

typedef struct {
    uint8_t number, op;
    uint32_t from, count; /* count 0: all */
} ble_log_request_t;

/* b holds at least BLE_LOG_REQUEST_MIN_LEN bytes; number is always filled in. */
ble_code_t ble_log_request_decode(const uint8_t *b, size_t len, ble_log_request_t *out);

/* How many records fit in a notification at this ATT MTU: 1 to BLE_LOG_BATCH_MAX. */
int ble_log_batch_size(uint16_t mtu);

/* The bytes in front of n records. */
void ble_log_batch_header(uint8_t number, uint8_t n, uint8_t out[BLE_LOG_BATCH_HEADER]);

void ble_log_end_encode(uint8_t number, ble_code_t code, uint32_t sent, uint32_t newest,
                        uint8_t out[BLE_LOG_END_LEN]);
