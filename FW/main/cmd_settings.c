/*
 * Settings commands (FW tasks 2.1, 2.2): show and change the settings, take
 * calibration points. The Host does the same over BLE from Phase 5.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "moisture_cal.h"
#include "app.h"
#include "settings.h"

static const char *TAG = "cmd_settings";

static void print_value(const setting_info_t *in, uint16_t v)
{
    if (in->may_be_unset && v == SETTINGS_UNSET) {
        printf("%-11s unset", in->key);
    } else {
        printf("%-11s %u %s", in->key, v, in->unit);
    }
}

static void print_settings(void)
{
    settings_t s;
    settings_get(&s);
    for (int i = 0; i < SETTING_COUNT; i++) {
        const setting_info_t *in = setting_info((setting_id_t)i);
        print_value(in, s.v[i]);
        printf("   (%u-%u%s, default ", in->min, in->max, in->may_be_unset ? " or 0" : "");
        if (in->may_be_unset && in->def == SETTINGS_UNSET) {
            printf("unset)\n");
        } else {
            printf("%u)\n", in->def);
        }
    }

    uint16_t ml = s.v[SETTING_AMOUNT_ML], dml = s.v[SETTING_FLOW_DML];
    uint32_t ms = settings_run_ms(ml, dml);
    if (ml == SETTINGS_UNSET) {
        printf("Watering: amount not set (at most %u ml at %u.%u ml/s)\n",
               settings_max_amount_ml(dml), dml / 10, dml % 10);
    } else {
        printf("Watering: %u ml = %lu.%01lu s at %u.%u ml/s (at most %u ml)\n", ml,
               (unsigned long)(ms / 1000), (unsigned long)(ms % 1000 / 100), dml / 10, dml % 10,
               settings_max_amount_ml(dml));
    }
    uint16_t dry = s.v[SETTING_CAL_DRY_MV], wet = s.v[SETTING_CAL_WET_MV];
    printf("Calibration: %s\n", moisture_cal_pair_ok(dry, wet) ? "dry and wet set" : "not calibrated");
    printf("Settings reset flag: %s\n",
           settings_reset_flag() ? "RAISED (settings lost or never set; `settings ack` clears it)" : "clear");
}

static int cmd_settings(int argc, char **argv)
{
    if (argc == 1) {
        print_settings();
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "ack") == 0) {
        esp_err_t err = settings_clear_reset_flag();
        app_refresh();
        printf("%s\n", err == ESP_OK ? "Settings reset flag cleared" : esp_err_to_name(err));
        return err == ESP_OK ? 0 : 1;
    }
    printf("usage:\n"
           "  settings        show every setting, its range and default\n"
           "  settings ack    clear the settings reset flag\n");
    return 1;
}

static int cmd_set(int argc, char **argv)
{
    if (argc == 3) {
        setting_id_t id = setting_find(argv[1]);
        char *end;
        long v = strtol(argv[2], &end, 10);
        if (id == SETTING_COUNT) {
            printf("No setting called %s; `settings` lists them\n", argv[1]);
            return 1;
        }
        if (*argv[2] != '\0' && *end == '\0' && v >= 0 && v <= UINT16_MAX) {
            char msg[128];
            esp_err_t err = settings_set(id, (uint16_t)v, msg, sizeof msg);
            printf("%s%s\n", err == ESP_OK ? "" : "Refused: ", msg);
            if (err == ESP_OK) {
                app_settings_changed(); /* the LED and Status follow a new critical level or calibration at once */
            }
            return err == ESP_OK ? 0 : 1;
        }
    }
    printf("usage: set <key> <value>   (`settings` lists the keys; 0 unsets amount_ml and the\n"
           "       calibration points; flow_dml is in 0.1 ml/s, so 10 ml/s is 100)\n");
    return 1;
}

static int cmd_calibrate(int argc, char **argv)
{
    if (argc == 2 && (strcmp(argv[1], "dry") == 0 || strcmp(argv[1], "wet") == 0)) {
        bool dry = strcmp(argv[1], "dry") == 0;
        app_status_t st;
        app_status(&st);
        uint32_t done = st.cal_done;
        char msg[128];
        /* a job in the app task (FW ADR-009) */
        if (app_calibrate(dry, msg, sizeof msg) != BLE_CODE_OK) {
            printf("%s\n", msg);
            return 1;
        }
        printf("%s (about %d s), keep the sensor still...\n", msg, MOISTURE_CAL_SAMPLES);
        /* The job never holds its caller; the console waits for its end in the status. */
        for (int i = 0; i < 300 && st.cal_done == done; i++) {
            vTaskDelay(pdMS_TO_TICKS(100));
            app_status(&st);
        }
        if (st.cal_done == done) {
            printf("No result after 30 s: see `status`\n");
            return 1;
        }
        printf("%s\n", st.cal_result);
        return st.cal_code == BLE_CODE_OK ? 0 : 1;
    }
    printf("usage:\n"
           "  calibrate dry   the pot's soil when truly dry: stored as 0 %%\n"
           "  calibrate wet   the soil after a thorough watering, drained: stored as 100 %%\n"
           "  (`set cal_dry_mv 0` / `set cal_wet_mv 0` clears a point)\n");
    return 1;
}

esp_err_t cmd_settings_register(void)
{
    static const esp_console_cmd_t cmds[] = {
        {.command = "settings", .help = "Show the settings; `settings ack` clears the reset flag",
         .hint = "[ack]", .func = cmd_settings},
        {.command = "set", .help = "Change a setting (checked against its range and the limits)",
         .hint = "<key> <value>", .func = cmd_set},
        {.command = "calibrate", .help = "Store the sensor's reading now as the dry (0 %) or wet (100 %) point",
         .hint = "dry | wet", .func = cmd_calibrate},
    };
    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmds[i]), TAG, "register %s", cmds[i].command);
    }
    return ESP_OK;
}
