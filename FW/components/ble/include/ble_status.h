/*
 * The Status message (System/PROTOCOL.md v1). Pure logic, no ESP-IDF headers
 * (FW ADR-005): the PC test and the Host's test share one example message.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BLE_PROTO_VERSION 1
#define BLE_STATUS_LEN 48
#define BLE_NONE_U8 255
#define BLE_NONE_U16 65535

/* flags */
#define BLE_ST_NOT_CALIBRATED  (1u << 0)
#define BLE_ST_OUT_OF_RANGE    (1u << 1)
#define BLE_ST_NO_READING      (1u << 2)
#define BLE_ST_FAULT           (1u << 3)
#define BLE_ST_LIMIT_WARNING   (1u << 4)
#define BLE_ST_SETTINGS_RESET  (1u << 5)
#define BLE_ST_LOG_UNAVAILABLE (1u << 6)
#define BLE_ST_CAL_RUNNING     (1u << 7)
#define BLE_ST_CHECK_DUE       (1u << 8)

typedef enum { BLE_PUMP_OFF, BLE_PUMP_AUTO, BLE_PUMP_MANUAL, BLE_PUMP_OTHER } ble_pump_t;

typedef struct {
    uint8_t pct;       /* BLE_NONE_U8: no valid % */
    uint16_t mv;       /* 0: none */
    uint16_t age_s;    /* BLE_NONE_U16: no reading since boot */
    uint16_t flags;    /* BLE_ST_* */
    uint16_t blockers; /* WATERING_BLOCK_*, the same bits */
    uint8_t pump;      /* ble_pump_t */
    uint8_t runs_24h;
    uint16_t pump_elapsed_ds, pump_planned_ds; /* 0.1 s */
    uint16_t next_hourly_s;
    uint16_t check_s;  /* BLE_NONE_U16: none timed */
    uint8_t cal_count, cal_wet, cal_code;
    uint16_t cal_mv, cal_spread_mv;
    uint32_t clock_s;  /* 0: not set */
    uint32_t uptime_s;
    uint32_t log_oldest, log_newest;
    uint32_t reading_ms; /* not sent: when the reading was taken, so each one is notified */
} ble_status_t;

void ble_status_encode(const ble_status_t *s, uint8_t out[BLE_STATUS_LEN]);

/* Whether nothing changed that a client should be told of: the running times, the clock
 * and the uptime don't count, but starting or ending one does. */
bool ble_status_same(const ble_status_t *a, const ble_status_t *b);

/* A duration for the u16 fields: 65535 means none, so it ends at 65534. */
uint16_t ble_u16_sat(int64_t v);
