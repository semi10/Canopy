/* Pump commands (FW task 1.2). The pump runs in the background: `pump stop` works meanwhile. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    if (argc == 2) {
        char *end;
        long s = strtol(argv[1], &end, 10);
        if (*argv[1] != '\0' && *end == '\0' && s >= 1 && s <= PUMP_MAX_S) {
            esp_err_t err = pump_run((uint32_t)s);
            if (err == ESP_ERR_INVALID_STATE) {
                printf("Pump already on: `pump stop` first\n");
            }
            return err == ESP_OK ? 0 : 1;
        }
    }
    printf("usage:\n"
           "  pump              is it running?\n"
           "  pump <seconds>    run for 1-%d s, then stop by itself\n"
           "  pump stop         stop now\n", PUMP_MAX_S);
    return 1;
}

esp_err_t cmd_pump_register(void)
{
    static const esp_console_cmd_t cmd = {
        .command = "pump", .help = "Run the pump for a time, stop it, or show its state",
        .hint = "[<seconds> | stop]", .func = cmd_pump,
    };
    ESP_RETURN_ON_ERROR(esp_console_cmd_register(&cmd), TAG, "register pump");
    return ESP_OK;
}
