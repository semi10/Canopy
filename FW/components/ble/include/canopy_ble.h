/*
 * ble: Bluetooth LE link to the Host (System/PROTOCOL.md v1, System ADR-004, ADR-013).
 *
 * FW task 5.2: connectable advertising, bonding inside the 1-minute pairing window,
 * unknown devices dropped after 5 s, up to 4 bonds, 2 connections, and the Status
 * characteristic (read only). Settings, commands, notifications and the log follow
 * in 5.3 and 5.4.
 *
 * Everything runs in the NimBLE host task; the functions below may be called from
 * any task and return at once.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ble_status.h"
#include "bond_list.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Advertised name. Must match canopy-proto DEVICE_NAME on the Host. */
#define CANOPY_BLE_DEVICE_NAME "Canopy"

#define CANOPY_BLE_WINDOW_S 60  /* the pairing window, unless a device pairs sooner */
#define CANOPY_BLE_ENCRYPT_S 5  /* outside it: encrypted with a stored bond by then, or dropped */
#define CANOPY_BLE_MAX_CONNS 2

/* Both are called from the NimBLE host task: they must not block. */
typedef struct {
    void (*get_status)(ble_status_t *out);
    /* The pairing window opened or closed, or a bonded device came or went. */
    void (*on_link)(bool window_open, int connected);
} canopy_ble_cfg_t;

/** Start the NimBLE stack and advertising. NVS must be initialised first. */
esp_err_t canopy_ble_start(const canopy_ble_cfg_t *cfg);

/** Open the pairing window (triple press) until a device pairs, for a minute at most; when
 *  open, start the minute again. */
void canopy_ble_open_window(void);

/** Drop every connection and delete every bond (console only, System ADR-013). */
void canopy_ble_clear_bonds(void);

typedef struct {
    int window_left_s; /* 0: closed */
    int links;         /* connections, a device not yet encrypted included */
    int connected;     /* of those, encrypted with a stored bond */
    bond_list_t bonds; /* most recently connected first */
} canopy_ble_info_t;

void canopy_ble_info(canopy_ble_info_t *out);

#ifdef __cplusplus
}
#endif
