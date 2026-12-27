/* Moisture commands (FW tasks 1.1, 2.2, 2.3): averaged sensor voltage in mV, % once
 * calibrated, and the app task's latest reading. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "freertos/FreeRTOS.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "moisture.h"
#include "moisture_cal.h"
#include "app.h"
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
    settings_t cfg; /* one copy, so dry and wet come from the same calibration */
    settings_get(&cfg);
    switch (moisture_percent(r.mv, cfg.v[SETTING_CAL_DRY_MV], cfg.v[SETTING_CAL_WET_MV], &pct)) {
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

static int print_last(void)
{
    app_status_t st;
    app_status(&st);
    const app_reading_t s = st.reading;
    if (!s.taken) {
        printf("No reading yet\n");
        return 0;
    }
    int64_t now = esp_timer_get_time();
    if (!s.read_ok) {
        printf("No valid %%: read failed");
    } else if (s.status == MOISTURE_PCT_OK) {
        printf("%u %% (%u mV)", s.pct, s.mv);
    } else {
        printf("No valid %%: %s (%u mV)",
               s.status == MOISTURE_PCT_NOT_CALIBRATED ? "not calibrated" : "sensor out of range", s.mv);
    }
    long ago = (long)((now - s.at_us) / 1000000);
    long next = st.next_minute_us > now ? (long)((st.next_minute_us - now + 999999) / 1000000) : 0;
    printf(", %ld s ago; next reading in %ld s%s\n", ago, next,
           st.reading_waits ? " (a due reading waits for the pump)" : "");
    return 0;
}

static int cmd_moisture(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "last") == 0) {
        return print_last();
    }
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
           "  moisture watch <s>      one reading a second for 1-%d s\n"
           "  moisture last           the latest minute reading (what the RGB LED shows)\n",
           WATCH_MAX_S);
    return 1;
}

esp_err_t cmd_moisture_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "moisture", .help = "Read the moisture sensor: % (once calibrated) and mV; `moisture watch <s>` repeats once a second; `moisture last` shows the latest minute reading",
        .hint = "[watch <s> | last]", .func = cmd_moisture,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "register moisture");
    return ESP_OK;
}
