/* What BLE shows of the C6, and its commands (see ble_app.h; System/PROTOCOL.md). */
#include "ble_app.h"

#include <string.h>

#include "app.h"
#include "canopy_ble.h"
#include "clock.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "flashlog.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "ir.h"
#include "ir_electra.h"
#include "leds.h"
#include "log_transfer.h"
#include "moisture_cal.h"
#include "settings.h"

static const char *TAG = "ble_app";

#define COMMANDS_WAITING 4
#define COMMAND_STACK 5120 /* an AC frame takes about 850 bytes of it */
#define COMMAND_PRIO 3 /* below the app task */

_Static_assert(SETTING_COUNT == BLE_SETTINGS_COUNT && SETTING_AUTO_ON == 0 && SETTING_CRIT_PCT == 1 &&
                   SETTING_AMOUNT_ML == 2 && SETTING_FLOW_DML == 3 && SETTING_SOAK_MIN == 4 &&
                   SETTING_PER_DAY == 5 && SETTING_CAL_DRY_MV == 6 && SETTING_CAL_WET_MV == 7,
               "PROTOCOL.md fixes the setting ids");
_Static_assert(WATERING_BLOCK_OFF == 1 << 0 && WATERING_BLOCK_NO_AMOUNT == 1 << 1 &&
                   WATERING_BLOCK_NOT_CALIBRATED == 1 << 2 && WATERING_BLOCK_OUT_OF_RANGE == 1 << 3 &&
                   WATERING_BLOCK_FAULT == 1 << 4 && WATERING_BLOCK_DAILY_LIMIT == 1 << 5 &&
                   WATERING_BLOCK_BUSY == 1 << 6,
               "PROTOCOL.md fixes the not-ready bits");
_Static_assert(IR_ELECTRA_COOL == 1 && IR_ELECTRA_HEAT == 2 && IR_ELECTRA_AUTO == 3 &&
                   IR_ELECTRA_DRY == 4 && IR_ELECTRA_FAN == 5 && IR_ELECTRA_FAN_LOW == 0 &&
                   IR_ELECTRA_FAN_MED == 1 && IR_ELECTRA_FAN_HIGH == 2 && IR_ELECTRA_FAN_AUTO == 3 &&
                   IR_ELECTRA_TEMP_MIN == 16 && IR_ELECTRA_TEMP_MAX == 30,
               "PROTOCOL.md fixes the AC's modes, fan speeds and temperatures");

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
        .cal_wet = a.cal_done && !a.cal_dry,
        .cal_code = (uint8_t)a.cal_code,
        .cal_mv = a.cal_mv,
        .cal_spread_mv = a.cal_spread_mv,
        .reading_ms = (uint32_t)(r->at_us / 1000),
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

static void get_settings(uint16_t v[BLE_SETTINGS_COUNT])
{
    settings_t s;
    settings_get(&s);
    memcpy(v, s.v, sizeof s.v);
}

/* ---- commands ----
 * They come in on the NimBLE host task, which must not wait, and are carried out one at a
 * time by a task of their own: most ask the app task, and reformatting the log holds its
 * caller while it erases the flash. */

typedef struct {
    canopy_ble_client_t from;
    uint8_t len;
    uint8_t data[BLE_COMMAND_MAX_LEN];
} job_t;

static QueueHandle_t s_jobs;

static void answer(canopy_ble_client_t to, const ble_command_t *c, ble_code_t code,
                   uint8_t setting, uint16_t limit)
{
    uint8_t b[BLE_RESULT_LEN];
    ble_result_encode(c->number, c->op, code, setting, limit, b);
    canopy_ble_send_result(to, b);
}

static ble_code_t change_settings(const ble_command_t *c, uint8_t *setting, uint16_t *limit)
{
    settings_t want = {0};
    memcpy(want.v, c->value, sizeof c->value);
    settings_err_t rule;
    setting_id_t bad;
    esp_err_t err = settings_change(&want, c->mask, &rule, &bad, limit);
    if (err == ESP_OK) {
        app_settings_changed();
        return BLE_CODE_OK;
    }
    if (rule == SETTINGS_OK) {
        return BLE_CODE_FLASH;
    }
    *setting = (uint8_t)bad;
    return rule == SETTINGS_ERR_TOO_LONG ? BLE_CODE_RUN_TOO_LONG : BLE_CODE_SETTING_RANGE;
}

static ble_code_t reformat_log(void)
{
    if (flashlog_available()) {
        return BLE_CODE_LOG_AVAILABLE;
    }
    esp_err_t err = flashlog_reinit();
    app_refresh();
    return err == ESP_OK ? BLE_CODE_OK : BLE_CODE_FLASH;
}

/* Nothing is kept (System ADR-008), and swing is always off (OVERVIEW, AC control). */
static ble_code_t send_ac(const ble_command_t *c)
{
    const ir_electra_t ac = {
        .power_toggle = c->ac_power == BLE_AC_SWITCH,
        .mode = c->ac_power == BLE_AC_OFF ? IR_ELECTRA_OFF : (ir_electra_mode_t)c->ac_mode,
        .fan = (ir_electra_fan_t)c->ac_fan,
        .temp_c = c->ac_temp_c,
    };
    return ir_send_electra(ir_electra_code(&ac)) == ESP_OK ? BLE_CODE_OK : BLE_CODE_IR;
}

static void run_job(const job_t *j)
{
    ble_command_t c;
    uint8_t setting = BLE_NO_SETTING;
    uint16_t limit = 0;
    ble_code_t code = ble_command_decode(j->data, j->len, &c);
    if (code == BLE_CODE_VERSION) {
        limit = BLE_PROTO_VERSION;
    }
    if (code == BLE_CODE_OK) {
        switch ((ble_op_t)c.op) {
        case BLE_OP_SET_TIME:
            code = app_time_set(c.unix_s, WATERING_BY_HOST, NULL, 0);
            break;
        case BLE_OP_ACK:
            code = app_ack(WATERING_BY_HOST, NULL, 0);
            break;
        case BLE_OP_WATER:
            code = app_water_start(WATERING_BY_HOST, NULL, 0);
            break;
        case BLE_OP_STOP:
            code = app_water_stop(WATERING_BY_HOST, NULL, 0);
            break;
        case BLE_OP_CALIBRATE:
            code = app_calibrate(!c.cal_wet, NULL, 0);
            break;
        case BLE_OP_CHANGE_SETTINGS:
            code = change_settings(&c, &setting, &limit);
            break;
        case BLE_OP_CLEAR_RESET:
            code = settings_clear_reset_flag() == ESP_OK ? BLE_CODE_OK : BLE_CODE_FLASH;
            app_refresh();
            break;
        case BLE_OP_LOG_REFORMAT:
            code = reformat_log();
            break;
        case BLE_OP_FLOW_RUN:
            code = app_flow_run(NULL, 0);
            break;
        case BLE_OP_AC:
            code = send_ac(&c);
            break;
        }
    }
    ESP_LOGI(TAG, "Command %u, operation %u: code %d", c.number, c.op, code);
    answer(j->from, &c, code, setting, limit);
}

static void command_task(void *arg)
{
    (void)arg;
    job_t j;
    for (;;) {
        if (xQueueReceive(s_jobs, &j, portMAX_DELAY) == pdTRUE) {
            run_job(&j);
        }
    }
}

static void on_command(canopy_ble_client_t from, const uint8_t *data, size_t len)
{
    job_t j = {.from = from, .len = (uint8_t)len};
    memcpy(j.data, data, len);
    if (xQueueSend(s_jobs, &j, 0) != pdTRUE) {
        const ble_command_t c = {.number = data[1], .op = data[2]};
        answer(from, &c, BLE_CODE_BUSY, BLE_NO_SETTING, 0);
    }
}

/* OVERVIEW, LEDs: 2 Hz during the pairing window, on while a device is connected. */
static void on_link(bool window_open, int connected)
{
    leds_blue_set(window_open ? LEDS_BLUE_BLINK : connected > 0 ? LEDS_BLUE_ON : LEDS_BLUE_OFF);
}

esp_err_t ble_app_start(void)
{
    static const canopy_ble_cfg_t cfg = {.get_status = get_status, .get_settings = get_settings,
                                         .on_command = on_command,
                                         .on_log_request = log_transfer_request, .on_link = on_link};
    s_jobs = xQueueCreate(COMMANDS_WAITING, sizeof(job_t));
    ESP_RETURN_ON_FALSE(s_jobs, ESP_ERR_NO_MEM, TAG, "command queue");
    ESP_RETURN_ON_FALSE(xTaskCreate(command_task, "ble_cmd", COMMAND_STACK, NULL, COMMAND_PRIO, NULL) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "command task");
    ESP_RETURN_ON_ERROR(log_transfer_start(), TAG, "log transfer");
    return canopy_ble_start(&cfg);
}
