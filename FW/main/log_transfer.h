/*
 * Sending the flash log to clients over BLE (System/PROTOCOL.md, Log transfer; FW
 * ADR-013), in a low-priority task of its own: one transfer per client at a time.
 */
#pragma once

#include "canopy_ble.h"
#include "esp_err.h"

/* Before BLE starts. */
esp_err_t log_transfer_start(void);

/* A request as it came in, at least BLE_LOG_REQUEST_MIN_LEN bytes. Never blocks. */
void log_transfer_request(canopy_ble_client_t from, const uint8_t *data, size_t len);
