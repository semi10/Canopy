/*
 * ble: Bluetooth LE link to the Host (System/PROTOCOL.md v1, System ADR-004, ADR-013).
 *
 * FW task 5.2: connectable advertising, bonding inside the 1-minute pairing window,
 * unknown devices dropped after 5 s, up to 4 bonds, 2 connections. FW task 5.3: Status
 * and Settings, read and notified, and commands with their results. FW task 5.4: the
 * log requests and records.
 *
 * Everything runs in the NimBLE host task; the functions below may be called from
 * any task and return at once.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ble_command.h"
#include "ble_log.h"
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

/* Which connection a command came from; a later connection never has the same one. */
typedef uint32_t canopy_ble_client_t;

/* All are called from the NimBLE host task: they must not block. */
typedef struct {
    void (*get_status)(ble_status_t *out);
    void (*get_settings)(uint16_t v[BLE_SETTINGS_COUNT]); /* by setting id */
    /* A command: at least BLE_COMMAND_MIN_LEN bytes, only valid during the call. Answer
     * it with canopy_ble_send_result(), now or later. */
    void (*on_command)(canopy_ble_client_t from, const uint8_t *data, size_t len);
    /* A log request: at least BLE_LOG_REQUEST_MIN_LEN bytes, only valid during the call. */
    void (*on_log_request)(canopy_ble_client_t from, const uint8_t *data, size_t len);
    /* The pairing window opened or closed, or a bonded device came or went. */
    void (*on_link)(bool window_open, int connected);
} canopy_ble_cfg_t;

/** Start the NimBLE stack and advertising. NVS must be initialised first. */
esp_err_t canopy_ble_start(const canopy_ble_cfg_t *cfg);

/** Open the pairing window (triple press) until a device pairs, for a minute at most; when
 *  open, start the minute again. */
void canopy_ble_open_window(void);

/** Something may have changed: notify Status and Settings to whoever subscribed, if a
 *  client should be told (ble_status_same). Cheap; does nothing before the start. */
void canopy_ble_update(void);

/** Notify a command's result to the client that sent it, unless it has gone. */
void canopy_ble_send_result(canopy_ble_client_t to, const uint8_t result[BLE_RESULT_LEN]);

typedef enum {
    CANOPY_BLE_SENT,
    CANOPY_BLE_FULL, /* try again in a moment: half of the buffers are kept for the rest */
    CANOPY_BLE_GONE, /* the client left, or no longer listens */
} canopy_ble_sent_t;

/** Notify a log message. Any task. */
canopy_ble_sent_t canopy_ble_send_log(canopy_ble_client_t to, const uint8_t *data, size_t len);

/** The ATT MTU of a client's connection; 23, the smallest, when it has gone. Any task. */
uint16_t canopy_ble_mtu(canopy_ble_client_t client);

/** Drop every connection and delete every bond (console only, System ADR-013). */
void canopy_ble_clear_bonds(void);

/** Tell every bonded device, now or when it next connects, to look at the characteristics
 * again. For a device that kept an old layout (console only). */
void canopy_ble_tell_changed(void);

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
