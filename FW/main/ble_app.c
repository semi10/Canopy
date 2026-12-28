/* What BLE shows of the C6 (see ble_app.h; System/PROTOCOL.md, Status). */
#include "ble_app.h"

#include "app.h"
#include "canopy_ble.h"
#include "clock.h"
#include "esp_timer.h"
#include "flashlog.h"
#include "leds.h"
#include "moisture_cal.h"
#include "settings.h"

_Static_assert(WATERING_BLOCK_OFF == 1 << 0 && WATERING_BLOCK_NO_AMOUNT == 1 << 1 &&
                   WATERING_BLOCK_NOT_CALIBRATED == 1 << 2 && WATERING_BLOCK_OUT_OF_RANGE == 1 << 3 &&
                   WATERING_BLOCK_FAULT == 1 << 4 && WATERING_BLOCK_DAILY_LIMIT == 1 << 5 &&
                   WATERING_BLOCK_BUSY == 1 << 6,
               "PROTOCOL.md fixes the not-ready bits");

/* The last calibration's code, point and spread stay 0 until task 5.3: the app task
 * only has its result as text so far. */
static void get_status(ble_status_t *o)
{
    app_status_t a;
    app_status(&a);
    settings_t s;
    settings_get(&s);
    int64_t now = esp_timer_get_time();
    const app_reading_t *r = &a.reading;
    bool have = r->taken && r->read_ok;

    *o = (ble_status_t){
        .pct = have && r->status == MOISTURE_PCT_OK ? r->pct : BLE_NONE_U8,
        .mv = have ? r->mv : 0,
        .age_s = r->taken ? ble_u16_sat((now - r->at_us) / 1000000) : BLE_NONE_U16,
        .blockers = (uint16_t)a.blockers,
        .pump = !a.pump_on                       ? BLE_PUMP_OFF
                : a.pump == WATERING_PUMP_AUTO   ? BLE_PUMP_AUTO
                : a.pump == WATERING_PUMP_MANUAL ? BLE_PUMP_MANUAL
                                                 : BLE_PUMP_OTHER,
        .runs_24h = a.runs_24h,
        .pump_elapsed_ds = a.pump_on ? ble_u16_sat(a.pump_elapsed_ms / 100) : 0,
        .pump_planned_ds = a.pump_on ? ble_u16_sat(a.pump_planned_ms / 100) : 0,
        .next_hourly_s = ble_u16_sat((a.next_hourly_us - now) / 1000000),
        .check_s = a.check_timer ? ble_u16_sat((a.check_at_us - now) / 1000000) : BLE_NONE_U16,
        .cal_count = (uint8_t)a.cal_done,
        .uptime_s = clock_uptime_s(),
    };
    if (!clock_now(&o->clock_s)) {
        o->clock_s = 0;
    }
    uint32_t cap;
    flashlog_range(&o->log_oldest, &o->log_newest, &cap);

    uint32_t f = 0;
    f |= moisture_cal_pair_ok(s.v[SETTING_CAL_DRY_MV], s.v[SETTING_CAL_WET_MV]) ? 0 : BLE_ST_NOT_CALIBRATED;
    f |= have && (r->mv < MOISTURE_VALID_MIN_MV || r->mv > MOISTURE_VALID_MAX_MV) ? BLE_ST_OUT_OF_RANGE : 0;
    f |= have ? 0 : BLE_ST_NO_READING;
    f |= a.fault ? BLE_ST_FAULT : 0;
    f |= a.warning ? BLE_ST_LIMIT_WARNING : 0;
    f |= settings_reset_flag() ? BLE_ST_SETTINGS_RESET : 0;
    f |= flashlog_available() ? 0 : BLE_ST_LOG_UNAVAILABLE;
    f |= a.cal_running ? BLE_ST_CAL_RUNNING : 0;
    f |= a.check_due ? BLE_ST_CHECK_DUE : 0;
    o->flags = (uint16_t)f;
}

/* OVERVIEW, LEDs: 2 Hz during the pairing window, on while a device is connected. */
static void on_link(bool window_open, int connected)
{
    leds_blue_set(window_open ? LEDS_BLUE_BLINK : connected > 0 ? LEDS_BLUE_ON : LEDS_BLUE_OFF);
}

esp_err_t ble_app_start(void)
{
    static const canopy_ble_cfg_t cfg = {.get_status = get_status, .on_link = on_link};
    return canopy_ble_start(&cfg);
}
