/*
 * The app task (FW ADR-009): the one task that runs the pump, the RGB LED, the
 * watering logic (components/watering) and its NVS store, and the moisture
 * readings for them.
 *
 * - Readings: one at boot and every minute for the RGB LED and Status; every hour
 *   from boot for the watering decision (System ADR-010, ADR-011); the check
 *   reading one soak delay after an automatic run. None while the pump runs: a due
 *   one waits until APP_AFTER_PUMP_MS after it stops.
 * - Inputs from timers, the button and the pump's on-stop callback arrive as task
 *   notification bits, which never block the sender and are never lost; commands
 *   (console, BLE) arrive on a queue and get a reply.
 * - Calibration is a job of 10 readings 1 s apart (System ADR-010); the task stays
 *   free between them.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ble_codes.h"
#include "esp_err.h"
#include "gesture.h"
#include "moisture_cal.h"
#include "watering.h"

#define APP_MINUTE_MS 60000u
#define APP_AFTER_PUMP_MS 2000u
#define APP_FLOW_RUN_MS 10000u /* PROTOCOL.md: 500 ml at the largest flow rate */

typedef struct {
    bool taken;                   /* false until the first reading after boot */
    bool read_ok;                 /* false if the ADC read failed (then no valid %) */
    moisture_pct_status_t status; /* why there is no valid %, when there is none */
    uint8_t pct;                  /* valid only with read_ok and MOISTURE_PCT_OK */
    uint16_t mv;
    int64_t at_us;                /* uptime of the reading */
} app_reading_t;

typedef struct {
    app_reading_t reading; /* the latest reading */
    bool reading_waits;    /* a reading is due but waits for the pump to stop (+2 s) */
    int64_t next_minute_us, next_hourly_us;
    watering_pump_t pump;  /* whose run the pump is on, as the watering logic sees it */
    bool pump_on;          /* the pump itself, raw `pump` runs included */
    uint32_t pump_elapsed_ms, pump_planned_ms;
    bool fault, warning, check_due;
    bool check_timer;      /* the check is timed (otherwise its run is still going) */
    int64_t check_at_us;
    uint8_t runs_24h, per_day;
    uint32_t blockers;     /* WATERING_BLOCK_* */
    bool cal_running;
    uint32_t cal_done;     /* calibration jobs finished since boot: a caller waits for it to change */
    ble_code_t cal_code;   /* the last job's result: BLE_CODE_OK when it stored its point */
    bool cal_dry;          /* which point it was */
    uint16_t cal_mv, cal_spread_mv; /* what it measured, also when refused; 0: nothing */
    char cal_result[112];  /* the last calibration's result, "" if none since boot */
} app_status_t;

/* Load the watering state and start the task. Call after settings_init, leds_init and
 * moisture_init, and before button_start. */
esp_err_t app_start(void);

/* A copy of the current status. Any task. */
void app_status(app_status_t *out);

/*
 * Commands, from any task but the app task. Each waits for the app task's answer,
 * which comes within milliseconds: BLE_CODE_OK or why not (the codes of PROTOCOL.md).
 * msg (may be NULL) says the same, or what was done, in words for the console.
 */
ble_code_t app_water_start(watering_by_t by, char *msg, size_t len);
ble_code_t app_water_stop(watering_by_t by, char *msg, size_t len);
ble_code_t app_ack(watering_by_t by, char *msg, size_t len);
/* The flow calibration run: the pump for APP_FLOW_RUN_MS, whatever the amount (System
 * ADR-007). Not a watering: no daily count, no check, no log record. */
ble_code_t app_flow_run(char *msg, size_t len);
/* Start a calibration job and return at once (Phase 3 review): BLE_CODE_OK when it started,
 * or refused with the reason. The job takes about 10 s; its end shows in app_status():
 * cal_done goes up, with cal_code and cal_result. The caller is never held meanwhile. */
ble_code_t app_calibrate(bool dry, char *msg, size_t len);

/* Set the clock (Unix seconds, UTC): console `time set`, BLE. Writes a
 * time record when System ADR-012 says so, and the watering logic then counts the
 * stored runs by their real ages. Refused for a time before 2026. */
ble_code_t app_time_set(uint32_t unix_s, watering_by_t by, char *msg, size_t len);

/* A setting changed: take a reading now, so the LED and Status follow at once. */
void app_settings_changed(void);

/* Something Status shows changed outside the app task (the log, the settings reset flag,
 * a raw `pump` run): publish it. */
void app_refresh(void);

/* Debug (console `water hourly`): take the hourly reading and decision now; the
 * hourly schedule from boot stays as it is. */
void app_debug_hourly_now(void);

/* true: the `led` debug commands own the RGB LED; false: the app shows the moisture again. */
void app_led_manual(bool manual);

/* For button_start(): the gesture callback, and "swallow a press": the pump is running. */
void app_on_gesture(gesture_t g);
bool app_button_swallow(void);
