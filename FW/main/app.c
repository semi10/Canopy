/* The app task (see app.h, FW ADR-009). */
#include "app.h"
#include "canopy_ble.h"

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "clock.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "flashlog.h"
#include "freertos/task.h"
#include "leds.h"
#include "moisture.h"
#include "pump.h"
#include "settings.h"
#include "watering_record.h"
#include "watering_store.h"

static const char *TAG = "app";
static const char *TAG_W = "watering";

/* Notification bits: every input but commands. */
#define BIT_MINUTE       (1u << 0)
#define BIT_HOURLY       (1u << 1)
#define BIT_CHECK        (1u << 2)
#define BIT_AFTER_PUMP   (1u << 3) /* 2 s after the pump stopped: due readings may go */
#define BIT_CAL_STEP     (1u << 4)
#define BIT_CMD          (1u << 5)
#define BIT_PUMP_TIME_UP (1u << 6)
#define BIT_PUMP_STOPPED (1u << 7)
#define BIT_PUMP_GUARD   (1u << 8)
#define BIT_BTN_SHORT    (1u << 9)
#define BIT_BTN_HOLD     (1u << 10)
#define BIT_BTN_TRIPLE   (1u << 11)
#define BIT_BTN_PRESS    (1u << 12)
#define BIT_POKE         (1u << 13) /* a setting changed: read now */
#define BIT_LED          (1u << 14) /* redraw the RGB LED, publish the status */

#define TASK_STACK 4096
#define TASK_PRIO 4
#define CMD_QUEUE_LEN 4

typedef enum {
    CMD_WATER_START,
    CMD_WATER_STOP,
    CMD_ACK,
    CMD_CALIBRATE,
    CMD_TIME_SET,
    CMD_FLOW_RUN,
} cmd_type_t;

typedef struct {
    SemaphoreHandle_t done;
    ble_code_t code;
    char *msg;
    size_t len;
} reply_t;

typedef struct {
    cmd_type_t type;
    watering_by_t by;
    bool dry;
    uint32_t unix_s;
    reply_t *reply;
} cmd_t;

static TaskHandle_t s_task;
static QueueHandle_t s_cmds;
static esp_timer_handle_t s_t_minute, s_t_hourly, s_t_check, s_t_after_pump, s_t_cal;

/* Shared with other tasks, under s_mux. */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static app_status_t s_status;
static bool s_led_manual;

/* The app task's own state. */
static watering_t s_w;
static settings_t s_set;        /* refreshed at every wake-up */
static app_reading_t s_reading;
static bool s_due_minute, s_due_hourly, s_due_check;
static int64_t s_quiet_from_us; /* readings wait until 2 s after the last pump stop */
static struct {
    bool active;
    bool dry;
    int n;
    uint16_t mv[MOISTURE_CAL_SAMPLES];
    uint32_t done;
    ble_code_t code;
    bool last_dry;
    uint16_t point, spread; /* 0: not measured */
    char result[sizeof s_status.cal_result];
} s_cal;

static void say(char *msg, size_t len, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(char *msg, size_t len, const char *fmt, ...)
{
    if (msg && len) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(msg, len, fmt, ap);
        va_end(ap);
    }
}

static void notify(uint32_t bits)
{
    if (s_task) {
        xTaskNotify(s_task, bits, eSetBits);
    }
}

static void on_timer(void *arg)
{
    notify((uint32_t)(uintptr_t)arg);
}

static void on_pump_stop(pump_end_t end)
{
    notify(end == PUMP_END_TIME_UP ? BIT_PUMP_TIME_UP
           : end == PUMP_END_GUARD ? BIT_PUMP_GUARD
                                   : BIT_PUMP_STOPPED);
}

static watering_now_t now_wt(void)
{
    watering_now_t now = {.up_ms = (uint64_t)esp_timer_get_time() / 1000u};
    if (!clock_now(&now.clock_s)) {
        now.clock_s = 0; /* not set: stored runs count from boot (System ADR-011) */
    }
    return now;
}

static bool pump_busy(void)
{
    return pump_running(NULL, NULL) || esp_timer_get_time() < s_quiet_from_us;
}

static bool has_pct(const app_reading_t *r)
{
    return r->taken && r->read_ok && r->status == MOISTURE_PCT_OK;
}

/* ---- the RGB LED and the status ---- */

static void show(void)
{
    portENTER_CRITICAL(&s_mux);
    bool manual = s_led_manual;
    portEXIT_CRITICAL(&s_mux);
    if (manual) {
        return;
    }
    if (s_w.fault) {
        leds_rgb_fault(); /* takes priority (System OVERVIEW, LEDs) */
    } else if (has_pct(&s_reading)) {
        leds_rgb_moisture(s_reading.pct, (uint8_t)s_set.v[SETTING_CRIT_PCT]);
    } else if (s_reading.taken) {
        leds_rgb_no_reading();
    }
}

/* esp_timer_get_expiry_time() refuses periodic timers. A periodic esp_timer sets each
 * alarm to the previous alarm + period, so the next tick follows from its start time. */
static int64_t s_periodic_start_us;

static int64_t next_tick_us(int64_t period_us)
{
    int64_t now = esp_timer_get_time();
    return s_periodic_start_us + ((now - s_periodic_start_us) / period_us + 1) * period_us;
}

static void publish(void)
{
    app_status_t st = {0};
    watering_now_t now = now_wt();
    st.reading = s_reading;
    st.reading_waits = (s_due_minute || s_due_hourly || s_due_check) && pump_busy();
    st.pump = s_w.pump;
    st.fault = s_w.fault;
    st.warning = s_w.warning;
    st.check_due = s_w.check_due;
    st.check_timer = s_w.check_timer;
    st.check_at_us = (int64_t)s_w.check_at_ms * 1000;
    st.runs_24h = watering_runs_24h(&s_w, &now);
    st.per_day = (uint8_t)s_set.v[SETTING_PER_DAY];
    bool out_of_range = s_reading.taken &&
                        (!s_reading.read_ok || s_reading.status == MOISTURE_PCT_OUT_OF_RANGE);
    st.blockers = watering_blockers(&s_w, &now, &s_set, out_of_range);
    st.cal_running = s_cal.active;
    st.cal_done = s_cal.done;
    st.cal_code = s_cal.code;
    st.cal_dry = s_cal.last_dry;
    st.cal_mv = s_cal.point;
    st.cal_spread_mv = s_cal.spread;
    memcpy(st.cal_result, s_cal.result, sizeof st.cal_result);
    portENTER_CRITICAL(&s_mux);
    s_status = st;
    portEXIT_CRITICAL(&s_mux);
    canopy_ble_update(); /* notifies the clients if something they show changed */
}

/* ---- the watering logic ---- */

static void log_entry(const watering_log_t *e)
{
    switch (e->type) {
    case WATERING_LOG_AUTO_STOPPED:
    case WATERING_LOG_FAULT_ACK:
    case WATERING_LOG_MANUAL_START:
    case WATERING_LOG_MANUAL_STOP:
        ESP_LOGI(TAG_W, "%s (by %s)", watering_log_name(e->type), watering_by_name(e->by));
        break;
    case WATERING_LOG_CHECK_FAILED:
    case WATERING_LOG_WARNING_RAISED:
    case WATERING_LOG_GUARD_STOP:
    case WATERING_LOG_PUMP_FAILED:
    case WATERING_LOG_STATE_LOST:
        ESP_LOGW(TAG_W, "%s", watering_log_name(e->type));
        break;
    default:
        ESP_LOGI(TAG_W, "%s", watering_log_name(e->type));
        break;
    }
}

static watering_refusal_t feed(watering_event_t ev);

/* The flash log records of one call's entries (System ADR-012); sample is the
 * reading the call was about (flashlog_sample_data). */
static void log_records(const watering_out_t *out, uint32_t sample)
{
    for (int i = 0; i < out->n_log; i++) {
        watering_record_t rec = watering_log_record(&out->log[i], sample);
        if (rec.type == 0) {
            continue;
        }
        esp_err_t err = flashlog_append(rec.type, rec.flags, rec.data, NULL);
        if (err != ESP_OK) {
            ESP_LOGE(TAG_W, "Writing the log record failed: %s", esp_err_to_name(err));
        }
    }
}

/* Carry out the actions of one call, in the order watering.h asks for. */
static void apply(const watering_out_t *out, uint32_t sample)
{
    bool saved = true;
    if (out->save) {
        watering_saved_t sv;
        watering_get_saved(&s_w, &sv);
        esp_err_t err = watering_store_save(&sv);
        if (err != ESP_OK) {
            saved = false;
            ESP_LOGE(TAG_W, "Saving the watering state failed: %s", esp_err_to_name(err));
        }
    }
    if (out->pump_stop) {
        pump_stop(); /* its on-stop callback notifies this task: handled at the next wake-up */
    }
    bool start_failed = false;
    if (out->pump_start_ms) {
        if (!saved && s_w.pump == WATERING_PUMP_AUTO) {
            /* An automatic run is stored before the pump starts, or not at all. */
            ESP_LOGE(TAG_W, "Automatic run not started: its record could not be stored");
            start_failed = true;
        } else {
            esp_err_t err = pump_run_ms(out->pump_start_ms);
            if (err != ESP_OK) {
                ESP_LOGE(TAG_W, "Pump start failed: %s", esp_err_to_name(err));
                start_failed = true;
            }
        }
    }
    if (out->check_cancel || out->check_set) {
        esp_timer_stop(s_t_check);
    }
    if (out->check_set) {
        int64_t delay_us = (int64_t)out->check_at_ms * 1000 - esp_timer_get_time();
        if (delay_us <= 0) {
            notify(BIT_CHECK);
        } else {
            esp_timer_start_once(s_t_check, (uint64_t)delay_us);
        }
        ESP_LOGI(TAG_W, "Check reading in %lld s", (long long)(delay_us > 0 ? (delay_us + 500000) / 1000000 : 0));
    }
    for (int i = 0; i < out->n_log; i++) {
        log_entry(&out->log[i]);
    }
    log_records(out, sample);
    if (start_failed) {
        feed((watering_event_t){.type = WATERING_EV_PUMP_ENDED, .pump_end = WATERING_PUMP_FAILED});
    }
}

/* sample: the reading of an hourly or check event, for its record (flashlog_sample_data). */
static watering_refusal_t feed_sample(watering_event_t ev, uint32_t sample)
{
    watering_now_t now = now_wt();
    watering_out_t out;
    watering_handle(&s_w, &ev, &now, &s_set, &out);
    apply(&out, sample);
    return out.refused;
}

static watering_refusal_t feed(watering_event_t ev)
{
    return feed_sample(ev, 0);
}

/* ---- readings ---- */

static void log_reading(const app_reading_t *prev, const app_reading_t *r, bool hourly)
{
    bool changed = !prev->taken || prev->read_ok != r->read_ok || prev->status != r->status ||
                   (has_pct(r) && prev->pct != r->pct);
    esp_log_level_t lvl = (changed || hourly) ? ESP_LOG_INFO : ESP_LOG_DEBUG;
    const char *what = hourly ? "Hourly reading" : "Moisture";
    if (has_pct(r)) {
        ESP_LOG_LEVEL_LOCAL(lvl, TAG, "%s %u %% (%u mV)", what, r->pct, r->mv);
    } else {
        const char *why = !r->read_ok ? "read failed"
                          : r->status == MOISTURE_PCT_NOT_CALIBRATED ? "not calibrated"
                                                                     : "sensor out of range";
        ESP_LOG_LEVEL_LOCAL(lvl, TAG, "%s: no valid %% (%s, %u mV)", what, why, r->mv);
    }
}

/* Take the due readings, unless the pump runs or stopped less than 2 s ago. One
 * reading serves all that are due: the check first, then the hourly decision. */
static void take_due_readings(void)
{
    if (!(s_due_minute || s_due_hourly || s_due_check) || pump_busy()) {
        return; /* BIT_AFTER_PUMP brings us back */
    }
    app_reading_t r = {.taken = true, .at_us = esp_timer_get_time()};
    moisture_reading_t m;
    esp_err_t err = moisture_read(&m);
    if (pump_busy()) {
        return; /* the pump started during the reading: try again after it */
    }
    if (err == ESP_OK) {
        r.read_ok = true;
        r.mv = m.mv;
        r.status = moisture_percent(m.mv, s_set.v[SETTING_CAL_DRY_MV], s_set.v[SETTING_CAL_WET_MV],
                                    &r.pct);
    } else {
        ESP_LOGW(TAG, "Moisture read failed: %s", esp_err_to_name(err));
    }
    app_reading_t prev = s_reading;
    s_reading = r;
    log_reading(&prev, &r, s_due_hourly);

    watering_reading_t wr = {.valid = has_pct(&r), .pct = r.pct};
    uint32_t sample = flashlog_sample_data(r.mv, has_pct(&r) ? r.pct : -1);
    s_due_minute = false;
    if (s_due_check) {
        s_due_check = false;
        feed_sample((watering_event_t){.type = WATERING_EV_CHECK, .reading = wr}, sample);
    }
    if (s_due_hourly) {
        s_due_hourly = false;
        feed_sample((watering_event_t){.type = WATERING_EV_HOURLY, .reading = wr}, sample);
    }
}

/* ---- calibration job ---- */

static void cal_finish(ble_code_t code, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void cal_finish(ble_code_t code, const char *fmt, ...)
{
    esp_timer_stop(s_t_cal);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_cal.result, sizeof s_cal.result, fmt, ap);
    va_end(ap);
    ESP_LOG_LEVEL_LOCAL(code == BLE_CODE_OK ? ESP_LOG_INFO : ESP_LOG_WARN, TAG, "Calibration: %s",
                        s_cal.result);
    s_cal.active = false;
    s_cal.code = code;
    s_cal.last_dry = s_cal.dry;
    s_cal.done++;
    if (code == BLE_CODE_OK) {
        s_due_minute = true; /* the LED follows the new calibration */
    }
}

static void cal_step(void)
{
    if (!s_cal.active) {
        return;
    }
    const char *name = s_cal.dry ? "dry" : "wet";
    if (pump_busy()) {
        cal_finish(BLE_CODE_PUMP_RUNNING, "%s point not taken: the pump started", name);
        return;
    }
    moisture_reading_t r;
    if (moisture_read(&r) != ESP_OK) {
        cal_finish(BLE_CODE_CAL_READ, "%s point not taken: sensor read failed", name);
        return;
    }
    s_cal.mv[s_cal.n++] = r.mv;
    if (s_cal.n < MOISTURE_CAL_SAMPLES) {
        return;
    }
    uint16_t point, spread;
    moisture_cal_result_t res = moisture_cal_point(s_cal.mv, MOISTURE_CAL_SAMPLES, &point, &spread);
    s_cal.point = point;
    s_cal.spread = spread;
    switch (res) {
    case MOISTURE_CAL_OK:
        break;
    case MOISTURE_CAL_SPREAD:
        cal_finish(BLE_CODE_CAL_SPREAD,
                   "%s point not taken: readings spread %u mV (at most %u); keep the sensor still",
                   name, spread, MOISTURE_CAL_MAX_SPREAD_MV);
        return;
    default:
        cal_finish(BLE_CODE_CAL_RANGE,
                   "%s point not taken: %u mV is outside %u-%u mV; is the sensor connected?", name,
                   point, MOISTURE_VALID_MIN_MV, MOISTURE_VALID_MAX_MV);
        return;
    }
    char why[96];
    esp_err_t err = settings_set(s_cal.dry ? SETTING_CAL_DRY_MV : SETTING_CAL_WET_MV, point, why,
                                 sizeof why);
    settings_get(&s_set);
    if (err == ESP_OK) {
        cal_finish(BLE_CODE_OK, "%s point set: %u mV (readings spread %u mV)", name, point, spread);
    } else {
        cal_finish(err == ESP_ERR_INVALID_ARG ? BLE_CODE_CAL_ORDER : BLE_CODE_FLASH, "%s point (%u mV) not stored: %s", name, point, why);
    }
}

static void cal_start(const cmd_t *c)
{
    const char *name = c->dry ? "dry" : "wet";
    if (s_cal.active) {
        c->reply->code = BLE_CODE_CAL_RUNNING;
        say(c->reply->msg, c->reply->len, "%s point not taken: a calibration is already running", name);
        xSemaphoreGive(c->reply->done);
        return;
    }
    if (pump_busy()) {
        c->reply->code = BLE_CODE_PUMP_RUNNING;
        say(c->reply->msg, c->reply->len, "%s point not taken: the pump is running", name);
        xSemaphoreGive(c->reply->done);
        return;
    }
    s_cal.active = true;
    s_cal.dry = c->dry;
    s_cal.n = 0;
    s_cal.point = s_cal.spread = 0;
    c->reply->code = BLE_CODE_OK;
    say(c->reply->msg, c->reply->len, "%s point: taking %d readings 1 s apart", name,
        MOISTURE_CAL_SAMPLES);
    xSemaphoreGive(c->reply->done); /* the result comes through the status */
    esp_timer_start_periodic(s_t_cal, 1000 * 1000);
    cal_step(); /* the first reading now, then one a second */
}

/* ---- the clock ---- */

/* Set the clock, write the time record the rule asks for (System ADR-012), and let
 * the watering logic give its runs their real ages. Replies itself. */
static void time_set(const cmd_t *c)
{
    reply_t *rp = c->reply;
    uint32_t up_s = clock_uptime_s();
    clock_set_result_t r = clock_set(c->unix_s);
    rp->code = BLE_CODE_OK; /* set, even if its record could not be written */
    esp_err_t lerr = ESP_OK;
    switch (r.kind) {
    case CLOCK_SET_REFUSED:
        rp->code = BLE_CODE_TIME_TOO_EARLY;
        say(rp->msg, rp->len, "Refused: %lu is before 2026-01-01 (Unix seconds, UTC)",
            (unsigned long)c->unix_s);
        xSemaphoreGive(rp->done);
        return;
    case CLOCK_SET_FIRST:
        lerr = flashlog_append(FLASHLOG_TIME_SET, 0, up_s, NULL);
        say(rp->msg, rp->len, "Clock set at %lu s since boot (%s)", (unsigned long)up_s,
            lerr == ESP_OK ? "logged" : "NOT logged: writing the record failed");
        ESP_LOGI(TAG, "Clock set at %lu s since boot", (unsigned long)up_s);
        break;
    case CLOCK_SET_JUMP:
        lerr = flashlog_append(FLASHLOG_TIME_JUMP, 0, (uint32_t)r.correction_s, NULL);
        say(rp->msg, rp->len, "Clock moved %+ld s (%s)", (long)r.correction_s,
            lerr == ESP_OK ? "logged as a jump" : "NOT logged: writing the record failed");
        ESP_LOGW(TAG, "Clock moved %+ld s", (long)r.correction_s);
        break;
    case CLOCK_SET_ADJUST:
        say(rp->msg, rp->len, "Clock adjusted by %+lld ms (not logged)", (long long)r.correction_ms);
        break;
    }
    if (lerr != ESP_OK) {
        ESP_LOGE(TAG, "Writing the time record failed: %s", esp_err_to_name(lerr));
    }
    xSemaphoreGive(rp->done);
    feed((watering_event_t){.type = WATERING_EV_CLOCK_SET, .by = c->by});
}

/* ---- commands and the button ---- */

static ble_code_t refusal_code(watering_refusal_t r)
{
    switch (r) {
    case WATERING_REFUSED_NO_AMOUNT:   return BLE_CODE_NO_AMOUNT;
    case WATERING_REFUSED_BUSY:        return BLE_CODE_PUMP_RUNNING;
    case WATERING_REFUSED_NOT_RUNNING: return BLE_CODE_PUMP_NOT_RUNNING;
    case WATERING_REFUSED_NO_FAULT:    return BLE_CODE_NO_FAULT;
    default:                           return BLE_CODE_OK;
    }
}

/* Manual watering, from any side. A raw run (`pump`, the flow calibration) is not the
 * watering logic's, so it is looked for here. */
static watering_refusal_t start_manual(watering_by_t by)
{
    if (s_w.pump == WATERING_PUMP_IDLE && pump_running(NULL, NULL)) {
        return WATERING_REFUSED_BUSY;
    }
    return feed((watering_event_t){.type = WATERING_EV_MANUAL_START, .by = by});
}

static void flow_run(reply_t *rp)
{
    esp_err_t err = pump_run_ms(APP_FLOW_RUN_MS);
    rp->code = err == ESP_OK                  ? BLE_CODE_OK
               : err == ESP_ERR_INVALID_STATE ? BLE_CODE_PUMP_RUNNING
                                              : BLE_CODE_PUMP_FAILED;
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Flow calibration run: %u s", APP_FLOW_RUN_MS / 1000);
        say(rp->msg, rp->len, "Flow calibration: the pump runs for %u s", APP_FLOW_RUN_MS / 1000);
    } else {
        say(rp->msg, rp->len, "Refused: %s", err == ESP_ERR_INVALID_STATE
                ? watering_refusal_text(WATERING_REFUSED_BUSY) : "the pump did not start");
    }
    xSemaphoreGive(rp->done);
}

/* Stop any run; the button and `water stop` also stop a raw `pump` run. */
static watering_refusal_t stop_any(watering_by_t by)
{
    watering_refusal_t r = feed((watering_event_t){.type = WATERING_EV_STOP, .by = by});
    if (r == WATERING_REFUSED_NOT_RUNNING && pump_running(NULL, NULL)) {
        pump_stop();
        r = WATERING_OK;
    }
    return r;
}

static void handle_cmd(const cmd_t *c)
{
    reply_t *rp = c->reply;
    watering_refusal_t r;
    switch (c->type) {
    case CMD_CALIBRATE:
        cal_start(c);
        return; /* it replies itself */
    case CMD_TIME_SET:
        time_set(c);
        return; /* it replies itself */
    case CMD_FLOW_RUN:
        flow_run(rp);
        return; /* it replies itself */
    case CMD_WATER_START:
        r = start_manual(c->by);
        if (r == WATERING_OK && s_w.pump != WATERING_PUMP_MANUAL) {
            rp->code = BLE_CODE_PUMP_FAILED;
            say(rp->msg, rp->len, "The pump did not start");
            xSemaphoreGive(rp->done);
            return;
        }
        if (r == WATERING_OK) {
            uint32_t ms = settings_run_ms(s_set.v[SETTING_AMOUNT_ML], s_set.v[SETTING_FLOW_DML]);
            say(rp->msg, rp->len, "Manual watering: %u ml, %lu.%01lu s", s_set.v[SETTING_AMOUNT_ML],
                (unsigned long)(ms / 1000), (unsigned long)(ms % 1000 / 100));
        }
        break;
    case CMD_WATER_STOP:
        r = stop_any(c->by);
        if (r == WATERING_OK) {
            say(rp->msg, rp->len, "Pump stopped");
        }
        break;
    case CMD_ACK:
        r = feed((watering_event_t){.type = WATERING_EV_ACK, .by = c->by});
        if (r == WATERING_OK) {
            say(rp->msg, rp->len, "Fault acknowledged");
        }
        break;
    default:
        r = WATERING_OK;
        break;
    }
    rp->code = refusal_code(r);
    if (r != WATERING_OK) {
        say(rp->msg, rp->len, "Refused: %s", watering_refusal_text(r));
    }
    xSemaphoreGive(rp->done);
}

static void handle_button(uint32_t bits)
{
    if (bits & BIT_BTN_PRESS) {
        ESP_LOGI(TAG, "Button pressed while the pump runs: stop");
        stop_any(WATERING_BY_BUTTON);
    }
    if (bits & BIT_BTN_SHORT) {
        watering_refusal_t r = feed((watering_event_t){.type = WATERING_EV_ACK, .by = WATERING_BY_BUTTON});
        if (r != WATERING_OK) {
            ESP_LOGI(TAG, "Short press: %s", watering_refusal_text(r));
        }
    }
    if (bits & BIT_BTN_HOLD) {
        watering_refusal_t r =
            start_manual(WATERING_BY_BUTTON);
        if (r != WATERING_OK) {
            ESP_LOGW(TAG, "2 s hold: manual watering refused: %s", watering_refusal_text(r));
        }
    }
    if (bits & BIT_BTN_TRIPLE) {
        canopy_ble_open_window(); /* it logs that it is open */
    }
}

static void handle_pump_end(uint32_t bits)
{
    if (!(bits & (BIT_PUMP_TIME_UP | BIT_PUMP_STOPPED | BIT_PUMP_GUARD))) {
        return;
    }
    s_quiet_from_us = esp_timer_get_time() + (int64_t)APP_AFTER_PUMP_MS * 1000;
    esp_timer_stop(s_t_after_pump);
    esp_timer_start_once(s_t_after_pump, (uint64_t)APP_AFTER_PUMP_MS * 1000);
    watering_pump_end_t end = (bits & BIT_PUMP_GUARD)     ? WATERING_PUMP_GUARD
                              : (bits & BIT_PUMP_STOPPED) ? WATERING_PUMP_STOPPED
                                                          : WATERING_PUMP_TIME_UP;
    feed((watering_event_t){.type = WATERING_EV_PUMP_ENDED, .pump_end = end});
}

/* ---- the task ---- */

static void app_task(void *arg)
{
    (void)arg;
    settings_get(&s_set);
    watering_saved_t sv;
    esp_err_t err = watering_store_load(&sv);
    if (err != ESP_OK) {
        ESP_LOGE(TAG_W, "Loading the watering state failed (%s): starting with none",
                 esp_err_to_name(err));
        sv = (watering_saved_t){.lost = true};
    }
    if (sv.lost && settings_lost_at_boot()) {
        /* A new C6 or an erased NVS: there was no state to lose, automatic watering is
         * Off, and the settings reset flag already tells the Host. */
        sv.lost = false;
    }
    watering_now_t now = now_wt();
    watering_out_t out;
    watering_init(&s_w, &sv, &now, &s_set, &out);
    ESP_LOGI(TAG_W, "State: fault %s, daily-limit warning %s, check %s, %u automatic run(s) counted",
             s_w.fault ? "RAISED" : "none", s_w.warning ? "RAISED" : "none",
             s_w.check_due ? "due" : "none", watering_runs_24h(&s_w, &now));
    apply(&out, 0);
    watering_get_saved(&s_w, &sv);
    err = watering_store_save(&sv); /* writes the marker if it is missing */
    if (err != ESP_OK) {
        ESP_LOGE(TAG_W, "Saving the watering state failed: %s", esp_err_to_name(err));
    }

    pump_set_on_stop(on_pump_stop);
    s_periodic_start_us = esp_timer_get_time();
    esp_timer_start_periodic(s_t_minute, (uint64_t)APP_MINUTE_MS * 1000);
    esp_timer_start_periodic(s_t_hourly, WATERING_HOUR_MS * 1000);
    notify(BIT_MINUTE); /* the first reading at once */

    for (;;) {
        uint32_t bits = 0;
        xTaskNotifyWait(0, UINT32_MAX, &bits, portMAX_DELAY);
        settings_get(&s_set);

        handle_pump_end(bits);
        if (bits & BIT_CMD) {
            cmd_t c;
            while (xQueueReceive(s_cmds, &c, 0) == pdTRUE) {
                handle_cmd(&c);
            }
        }
        handle_button(bits);
        if (bits & BIT_CAL_STEP) {
            cal_step();
        }
        if (bits & (BIT_MINUTE | BIT_POKE)) {
            s_due_minute = true;
        }
        if (bits & BIT_HOURLY) {
            s_due_hourly = true;
        }
        if (bits & BIT_CHECK) {
            s_due_check = true;
        }
        take_due_readings();
        show();
        publish();
    }
}

static esp_err_t make_timer(esp_timer_handle_t *t, uint32_t bit, const char *name)
{
    const esp_timer_create_args_t a = {.callback = on_timer, .arg = (void *)(uintptr_t)bit, .name = name};
    return esp_timer_create(&a, t);
}

esp_err_t app_start(void)
{
    ESP_RETURN_ON_FALSE(s_task == NULL, ESP_ERR_INVALID_STATE, TAG, "already started");
    s_cmds = xQueueCreate(CMD_QUEUE_LEN, sizeof(cmd_t));
    ESP_RETURN_ON_FALSE(s_cmds, ESP_ERR_NO_MEM, TAG, "queue");
    ESP_RETURN_ON_ERROR(make_timer(&s_t_minute, BIT_MINUTE, "app_minute"), TAG, "timer");
    ESP_RETURN_ON_ERROR(make_timer(&s_t_hourly, BIT_HOURLY, "app_hourly"), TAG, "timer");
    ESP_RETURN_ON_ERROR(make_timer(&s_t_check, BIT_CHECK, "app_check"), TAG, "timer");
    ESP_RETURN_ON_ERROR(make_timer(&s_t_after_pump, BIT_AFTER_PUMP, "app_after_pump"), TAG, "timer");
    ESP_RETURN_ON_ERROR(make_timer(&s_t_cal, BIT_CAL_STEP, "app_cal"), TAG, "timer");
    BaseType_t ok = xTaskCreate(app_task, "app", TASK_STACK, NULL, TASK_PRIO, &s_task);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ESP_LOGI(TAG, "App task started: readings every %u s, watering decision every %llu min from boot",
             APP_MINUTE_MS / 1000, (unsigned long long)(WATERING_HOUR_MS / 60000));
    return ESP_OK;
}

/* ---- the API for other tasks ---- */

static ble_code_t send_cmd(cmd_t c, char *msg, size_t len)
{
    assert(s_task != NULL && xTaskGetCurrentTaskHandle() != s_task); /* it would wait for itself */
    StaticSemaphore_t buf;
    reply_t rp = {.done = xSemaphoreCreateBinaryStatic(&buf), .code = BLE_CODE_OK, .msg = msg, .len = len};
    say(msg, len, "%s", "");
    c.reply = &rp;
    xQueueSend(s_cmds, &c, portMAX_DELAY);
    notify(BIT_CMD);
    /* The app task always replies, within milliseconds, and the reply lives on this
     * stack, so wait for it however long it takes. */
    xSemaphoreTake(rp.done, portMAX_DELAY);
    vSemaphoreDelete(rp.done);
    return rp.code;
}

ble_code_t app_water_start(watering_by_t by, char *msg, size_t len)
{
    return send_cmd((cmd_t){.type = CMD_WATER_START, .by = by}, msg, len);
}

ble_code_t app_water_stop(watering_by_t by, char *msg, size_t len)
{
    return send_cmd((cmd_t){.type = CMD_WATER_STOP, .by = by}, msg, len);
}

ble_code_t app_ack(watering_by_t by, char *msg, size_t len)
{
    return send_cmd((cmd_t){.type = CMD_ACK, .by = by}, msg, len);
}

ble_code_t app_flow_run(char *msg, size_t len)
{
    return send_cmd((cmd_t){.type = CMD_FLOW_RUN}, msg, len);
}

ble_code_t app_calibrate(bool dry, char *msg, size_t len)
{
    return send_cmd((cmd_t){.type = CMD_CALIBRATE, .dry = dry}, msg, len);
}

ble_code_t app_time_set(uint32_t unix_s, watering_by_t by, char *msg, size_t len)
{
    return send_cmd((cmd_t){.type = CMD_TIME_SET, .unix_s = unix_s, .by = by}, msg, len);
}

void app_settings_changed(void)
{
    notify(BIT_POKE);
}

void app_refresh(void)
{
    notify(BIT_LED);
}

void app_debug_hourly_now(void)
{
    notify(BIT_HOURLY);
}

void app_status(app_status_t *out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_status;
    portEXIT_CRITICAL(&s_mux);
    /* Read live: the snapshot is published only when the app task acts. */
    out->pump_on = pump_running(&out->pump_elapsed_ms, &out->pump_planned_ms);
    out->next_minute_us = next_tick_us((int64_t)APP_MINUTE_MS * 1000);
    out->next_hourly_us = next_tick_us((int64_t)WATERING_HOUR_MS * 1000);
}

void app_led_manual(bool manual)
{
    portENTER_CRITICAL(&s_mux);
    s_led_manual = manual;
    portEXIT_CRITICAL(&s_mux);
    if (!manual) {
        notify(BIT_LED);
    }
}

void app_on_gesture(gesture_t g)
{
    switch (g) {
    case GESTURE_SHORT:  notify(BIT_BTN_SHORT); break;
    case GESTURE_HOLD:   notify(BIT_BTN_HOLD); break;
    case GESTURE_TRIPLE: notify(BIT_BTN_TRIPLE); break;
    case GESTURE_PRESS:  notify(BIT_BTN_PRESS); break;
    case GESTURE_NONE:   break;
    }
}

bool app_button_swallow(void)
{
    return pump_running(NULL, NULL);
}
