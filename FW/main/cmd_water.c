/*
 * Watering commands (FW task 3.6): manual watering, the fault acknowledgement and
 * the cycle's status, all through the app task like the button and BLE (FW ADR-009).
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "esp_timer.h"

static const char *TAG = "cmd_water";

static int reply(ble_code_t code, const char *msg)
{
    printf("%s\n", msg);
    return code == BLE_CODE_OK ? 0 : 1;
}

static int cmd_water(int argc, char **argv)
{
    char msg[112];
    if (argc == 1) {
        return reply(app_water_start(WATERING_BY_CONSOLE, msg, sizeof msg), msg);
    }
    if (argc == 2 && strcmp(argv[1], "stop") == 0) {
        return reply(app_water_stop(WATERING_BY_CONSOLE, msg, sizeof msg), msg);
    }
    if (argc == 2 && strcmp(argv[1], "flow") == 0) {
        return reply(app_flow_run(msg, sizeof msg), msg);
    }
    if (argc == 2 && strcmp(argv[1], "hourly") == 0) {
        app_debug_hourly_now();
        printf("Hourly reading and watering decision requested (debug; the schedule stays)\n");
        return 0;
    }
    printf("usage:\n"
           "  water         manual watering: the set amount (`settings`)\n"
           "  water stop    stop any run now, manual or automatic\n"
           "  water flow    flow calibration: run the pump for 10 s; ml measured = flow_dml\n"
           "  water hourly  debug: take the hourly reading and decision now\n");
    return 1;
}

static int cmd_ack(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        printf("usage: ack   acknowledge the fault (like a short press of the button)\n");
        return 1;
    }
    char msg[112];
    return reply(app_ack(WATERING_BY_CONSOLE, msg, sizeof msg), msg);
}

static long secs_until(int64_t at_us, int64_t now_us)
{
    return at_us > now_us ? (long)((at_us - now_us + 999999) / 1000000) : 0;
}

static void print_blockers(uint32_t b)
{
    static const struct {
        uint32_t bit;
        const char *text;
    } reasons[] = {
        {WATERING_BLOCK_OFF, "switched off (`set auto_on 1`)"},
        {WATERING_BLOCK_NO_AMOUNT, "no watering amount (`set amount_ml`)"},
        {WATERING_BLOCK_NOT_CALIBRATED, "not calibrated (`calibrate dry|wet`)"},
        {WATERING_BLOCK_OUT_OF_RANGE, "sensor out of range"},
        {WATERING_BLOCK_FAULT, "fault (`ack`)"},
        {WATERING_BLOCK_DAILY_LIMIT, "daily limit reached"},
        {WATERING_BLOCK_BUSY, "a run or its check is under way"},
    };
    if (b == 0) {
        printf("ready\n");
        return;
    }
    printf("not ready:");
    const char *sep = " ";
    for (size_t i = 0; i < sizeof reasons / sizeof reasons[0]; i++) {
        if (b & reasons[i].bit) {
            printf("%s%s", sep, reasons[i].text);
            sep = "; ";
        }
    }
    printf("\n");
}

static int cmd_status(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    app_status_t st;
    app_status(&st);
    int64_t now = esp_timer_get_time();

    printf("Moisture:     ");
    const app_reading_t *r = &st.reading;
    if (!r->taken) {
        printf("no reading yet");
    } else if (!r->read_ok) {
        printf("no valid %% (read failed)");
    } else if (r->status == MOISTURE_PCT_OK) {
        printf("%u %% (%u mV)", r->pct, r->mv);
    } else {
        printf("no valid %% (%s, %u mV)",
               r->status == MOISTURE_PCT_NOT_CALIBRATED ? "not calibrated" : "sensor out of range",
               r->mv);
    }
    if (r->taken) {
        printf(", %ld s ago", (long)((now - r->at_us) / 1000000));
    }
    printf("\n");
    printf("Readings:     next in %ld s, next watering decision in %ld min%s\n",
           secs_until(st.next_minute_us, now), secs_until(st.next_hourly_us, now) / 60,
           st.reading_waits ? " (a reading waits for the pump)" : "");

    printf("Pump:         ");
    if (st.pump_on) {
        printf("%s, %lu.%01lu of %lu.%01lu s\n",
               st.pump == WATERING_PUMP_AUTO     ? "automatic run"
               : st.pump == WATERING_PUMP_MANUAL ? "manual run"
                                                 : "raw `pump` run",
               (unsigned long)(st.pump_elapsed_ms / 1000), (unsigned long)(st.pump_elapsed_ms % 1000 / 100),
               (unsigned long)(st.pump_planned_ms / 1000), (unsigned long)(st.pump_planned_ms % 1000 / 100));
    } else {
        printf("off\n");
    }
    printf("Fault:        %s\n", st.fault ? "RAISED (`ack` or a short press clears it)" : "none");
    printf("Daily-limit warning: %s\n", st.warning ? "RAISED" : "none");
    printf("Check:        ");
    if (!st.check_due) {
        printf("none\n");
    } else if (st.check_timer) {
        printf("in %ld s\n", secs_until(st.check_at_us, now));
    } else {
        printf("after the automatic run\n");
    }
    printf("Automatic runs in the last 24 h: %u of %u\n", st.runs_24h, st.per_day);
    printf("Automatic watering: ");
    print_blockers(st.blockers);
    printf("Calibration:  %s\n", st.cal_running ? "running"
                             : st.cal_result[0] ? st.cal_result
                                                : "none since boot");
    return 0;
}

esp_err_t cmd_water_register(void)
{
    static const esp_console_cmd_t cmds[] = {
        {.command = "water", .help = "Manual watering with the set amount; `water stop` stops any run",
         .hint = "[stop | flow | hourly]", .func = cmd_water},
        {.command = "ack", .help = "Acknowledge the fault", .func = cmd_ack},
        {.command = "status", .help = "Moisture, pump, fault, warning, check, daily count, and why automatic watering is not ready",
         .func = cmd_status},
    };
    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmds[i]), TAG, "register %s", cmds[i].command);
    }
    return ESP_OK;
}
