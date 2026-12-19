/*
 * ble: Bluetooth LE link to the Host (System/PROTOCOL.md).
 *
 * Phase 0 (FW task 0.5): non-connectable advertising as "Canopy" so clients
 * can find the C6. Connections, bonding, the pairing window and the GATT
 * service arrive in Phase 5.
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Advertised name. Must match canopy-proto DEVICE_NAME on the Host. */
#define CANOPY_BLE_DEVICE_NAME "Canopy"

/** Start the NimBLE stack and advertising. NVS must be initialised first. */
esp_err_t canopy_ble_start(void);

#ifdef __cplusplus
}
#endif
