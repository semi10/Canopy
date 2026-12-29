#include "app_console.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "cmd.h"
#include "driver/usb_serial_jtag.h"
#include "esp_check.h"
#include "esp_console.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linenoise/linenoise.h"

static const char *TAG = "console";

/*
 * Terminal probe workaround. esp_console_new_repl_stdio() sends ESC[5n and
 * waits 0.5 s for the terminal's ESC[0n reply. Right after a reset the PC is
 * still re-opening the USB port, so the reply can arrive late: linenoise then
 * falls back to dumb mode (no history or line editing), and the stray ESC[0n
 * is read as the start of the first command ("Unrecognized command").
 */
#define USB_HOST_WAIT_MS    2000 /* only paid when no PC is attached */
#define LATE_REPLY_WAIT_MS   500

static void wait_for_usb_host(void)
{
    for (int t = 0; t < USB_HOST_WAIT_MS && !usb_serial_jtag_is_connected(); t += 10) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

/* Discard input that arrived around the probe. If it holds the terminal's
 * reply, the terminal does support escape sequences: leave dumb mode. */
static void absorb_late_probe_reply(void)
{
    int fd = fileno(stdin);
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
        return;
    }
    char buf[16];
    size_t len = 0;
    for (int t = 0; t < LATE_REPLY_WAIT_MS; t += 10) {
        vTaskDelay(pdMS_TO_TICKS(10));
        char c;
        while (read(fd, &c, 1) == 1) {
            if (len < sizeof(buf) - 1) {
                buf[len++] = c;
            }
        }
    }
    fcntl(fd, F_SETFL, flags);
    buf[len] = '\0';

    if (len > 0) {
        bool reply = strstr(buf, "\x1b[0n") != NULL;
        if (reply && linenoiseIsDumbMode()) {
            linenoiseSetDumbMode(0);
        }
        ESP_LOGD(TAG, "Dropped %u byte(s) of early input%s", (unsigned)len,
                 reply ? ": late terminal reply, line editing on" : "");
    }
}

esp_err_t app_console_start(void)
{
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    cfg.prompt = "canopy>";

    wait_for_usb_host();
    ESP_RETURN_ON_ERROR(esp_console_new_repl_stdio(&cfg, &repl), TAG, "repl");
    absorb_late_probe_reply();

    /* esp_console_new_repl_stdio() has already registered "help". */
    ESP_RETURN_ON_ERROR(cmd_system_register(), TAG, "system commands");
    ESP_RETURN_ON_ERROR(cmd_diag_register(), TAG, "diag commands");
    ESP_RETURN_ON_ERROR(cmd_led_register(), TAG, "led commands");
    ESP_RETURN_ON_ERROR(cmd_ir_register(), TAG, "ir commands");
    ESP_RETURN_ON_ERROR(cmd_moisture_register(), TAG, "moisture commands");
    ESP_RETURN_ON_ERROR(cmd_pump_register(), TAG, "pump commands");
    ESP_RETURN_ON_ERROR(cmd_settings_register(), TAG, "settings commands");
    ESP_RETURN_ON_ERROR(cmd_water_register(), TAG, "water commands");
    ESP_RETURN_ON_ERROR(cmd_log_register(), TAG, "log commands");
    ESP_RETURN_ON_ERROR(cmd_time_register(), TAG, "time commands");
    ESP_RETURN_ON_ERROR(cmd_ble_register(), TAG, "ble commands");
    return esp_console_start_repl(repl);
}
