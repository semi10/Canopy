/*
 * Clock commands (FW task 4.3): show the clock, and set it through the app task
 * (as BLE will in Phase 5), which writes the time records (System ADR-012).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "clock.h"
#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "esp_system.h"

static const char *TAG = "cmd_time";

static const char *reset_name(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON:  return "power-on";
    case ESP_RST_SW:       return "software";
    case ESP_RST_PANIC:    return "panic";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_EXT:      return "external";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_USB:      return "USB (the console port opened)";
    case ESP_RST_JTAG:     return "JTAG";
    case ESP_RST_PWR_GLITCH: return "power glitch";
    case ESP_RST_CPU_LOCKUP: return "CPU lockup";
    default:               return "other";
    }
}

static void print_clock(void)
{
    uint64_t us;
    if (clock_now_us(&us)) {
        time_t t = (time_t)(us / 1000000u);
        struct tm tm;
        gmtime_r(&t, &tm);
        printf("%04d-%02d-%02d %02d:%02d:%02d.%03luZ (Unix %lu.%03lu)\n", tm.tm_year + 1900,
               tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
               (unsigned long)(us % 1000000u / 1000), (unsigned long)t,
               (unsigned long)(us % 1000000u / 1000));
    } else {
        printf("Not set\n");
    }
    printf("Up %lu s; last reset: %s; clock %s at boot\n", (unsigned long)clock_uptime_s(),
           reset_name(esp_reset_reason()), clock_kept_at_boot() ? "kept" : "not kept");
}

static int cmd_time(int argc, char **argv)
{
    if (argc == 1) {
        print_clock();
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "set") == 0) {
        char *end;
        unsigned long long v = strtoull(argv[2], &end, 10);
        if (*argv[2] == '\0' || *end != '\0' || v > UINT32_MAX) {
            printf("Not a Unix time: %s\n", argv[2]);
            return 1;
        }
        char msg[112];
        esp_err_t err = app_time_set((uint32_t)v, WATERING_BY_CONSOLE, msg, sizeof msg);
        printf("%s\n", msg);
        return err == ESP_OK ? 0 : 1;
    }
    printf("usage:\n"
           "  time               show the clock (UTC), the uptime and the last reset\n"
           "  time set <unix>    set the clock, Unix seconds UTC (on Linux: date +%%s)\n");
    return 1;
}

esp_err_t cmd_time_register(void)
{
    const esp_console_cmd_t c = {
        .command = "time", .help = "Show or set the clock (`time` for usage)", .func = cmd_time};
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&c), TAG, "register time");
    return ESP_OK;
}
