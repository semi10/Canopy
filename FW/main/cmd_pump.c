/* Pump commands (FW task 1.2). The pump runs in the background: `pump stop` works meanwhile.
 * A raw debug command: it bypasses the watering logic and its limits on ml (FW task 3.6). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "cmd.h"
#include "esp_check.h"
#include "esp_console.h"
#include "pump.h"

static const char *TAG = "cmd_pump";

static int cmd_pump(int argc, char **argv)
{
    if (argc == 1) {
        uint32_t elapsed, planned;
        if (pump_running(&elapsed, &planned)) {
            printf("Pump on: %lu of %lu ms\n", (unsigned long)elapsed, (unsigned long)planned);
        } else {
            printf("Pump off\n");
        }
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "stop") == 0) {
        pump_stop();
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "guard") == 0) {
        char *end;
        long s = strtol(argv[2], &end, 10);
        if (*argv[2] != '\0' && *end == '\0' && s >= 1 && s <= 10) {
            esp_err_t err = pump_run_ms((uint32_t)s * 1000u);
            app_refresh(); /* Status shows it */
            if (err == ESP_OK) {
                pump_debug_drop_timer();
                printf("Pump on for %ld s with its stop timer cancelled: the guard should stop it "
                       "1-1.5 s late\n", s);
            } else if (err == ESP_ERR_INVALID_STATE) {
                printf("Pump already on: `pump stop` first\n");
            }
            return err == ESP_OK ? 0 : 1;
        }
    }
    if (argc == 2) {
        char *end;
        long s = strtol(argv[1], &end, 10);
        if (*argv[1] != '\0' && *end == '\0' && s >= 1 && s <= PUMP_MAX_MS / 1000) {
            esp_err_t err = pump_run_ms((uint32_t)s * 1000u);
            app_refresh(); /* Status shows it */
            if (err == ESP_ERR_INVALID_STATE) {
                printf("Pump already on: `pump stop` first\n");
            }
            return err == ESP_OK ? 0 : 1;
        }
    }
    printf("usage:\n"
           "  pump              is it running?\n"
           "  pump <seconds>    run for 1-%u s, then stop by itself\n"
           "  pump stop         stop now\n"
           "  pump guard <s>    run 1-10 s with the stop timer cancelled: tests the guard\n"
           "Raw debug runs: no watering logic, no daily count, no check, no log record.\n",
           PUMP_MAX_MS / 1000);
    return 1;
}

esp_err_t cmd_pump_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "pump", .help = "Run the pump for a time, stop it, or show its state",
        .hint = "[<seconds> | stop | guard <s>]", .func = cmd_pump,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "register pump");
    return ESP_OK;
}
