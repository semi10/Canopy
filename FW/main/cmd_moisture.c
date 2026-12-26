/* Moisture commands (FW tasks 1.1, 2.2): averaged sensor voltage in mV, and % once calibrated. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "moisture.h"
#include "moisture_cal.h"
#include "settings.h"

static const char *TAG = "cmd_moisture";

#define WATCH_MAX_S 600

static bool print_reading(void)
{
    moisture_reading_t r;
    if (moisture_read(&r) != ESP_OK) {
        printf("read failed\n");
        return false;
    }
    uint8_t pct;
    switch (moisture_percent(r.mv, settings_value(SETTING_CAL_DRY_MV),
                             settings_value(SETTING_CAL_WET_MV), &pct)) {
    case MOISTURE_PCT_OK:
        printf("%3u %%  ", pct);
        break;
    case MOISTURE_PCT_NOT_CALIBRATED:
        printf("not calibrated  ");
        break;
    case MOISTURE_PCT_OUT_OF_RANGE:
        printf("out of range  ");
        break;
    }
    printf("%u mV  (min %u, max %u of %d samples)\n", r.mv, r.min_mv, r.max_mv, MOISTURE_SAMPLES);
    return true;
}

static int cmd_moisture(int argc, char **argv)
{
    if (argc == 1) {
        return print_reading() ? 0 : 1;
    }
    if (argc == 3 && strcmp(argv[1], "watch") == 0) {
        char *end;
        long s = strtol(argv[2], &end, 10);
        if (*argv[2] != '\0' && *end == '\0' && s >= 1 && s <= WATCH_MAX_S) {
            TickType_t next = xTaskGetTickCount();
            for (long i = 0; i < s; i++) {
                if (!print_reading()) {
                    return 1;
                }
                vTaskDelayUntil(&next, pdMS_TO_TICKS(1000));
            }
            return 0;
        }
    }
    printf("usage:\n"
           "  moisture                one averaged reading: %% once calibrated, and mV (higher is drier)\n"
           "  moisture watch <s>      one reading a second for 1-%d s\n", WATCH_MAX_S);
    return 1;
}

esp_err_t cmd_moisture_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "moisture", .help = "Read the moisture sensor: % (once calibrated) and mV; `moisture watch <s>` repeats once a second",
        .hint = "[watch <s>]", .func = cmd_moisture,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "register moisture");
    return ESP_OK;
}
