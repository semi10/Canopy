/*
 * Canopy firmware entry point.
 * Hardware modules, the app task (watering cycle, FW ADR-009) and the debug console. Behaviour: System/OVERVIEW.md.
 */
#include "app_console.h"
#include "button.h"
#include "clock.h"
#include "canopy_ble.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "flashlog.h"
#include "ir.h"
#include "moisture.h"
#include "leds.h"
#include "pump.h"
#include "app.h"
#include "settings.h"

static const char *TAG = "canopy";

/* The boot record (System ADR-012): the first record of every boot. */
static void log_boot(void)
{
    flashlog_reset_t r;
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   r = FLASHLOG_RESET_POWER_ON; break;
    case ESP_RST_SW:        r = FLASHLOG_RESET_SOFTWARE; break;
    case ESP_RST_PANIC:
    case ESP_RST_CPU_LOCKUP: r = FLASHLOG_RESET_PANIC; break;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:       r = FLASHLOG_RESET_WATCHDOG; break;
    case ESP_RST_BROWNOUT:  r = FLASHLOG_RESET_BROWNOUT; break;
    case ESP_RST_EXT:
    case ESP_RST_USB:
    case ESP_RST_JTAG:      r = FLASHLOG_RESET_EXTERNAL; break;
    default:                r = FLASHLOG_RESET_OTHER; break;
    }
    esp_err_t err = flashlog_append(FLASHLOG_BOOT, 0, r, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Writing the boot record failed: %s", esp_err_to_name(err));
    }
}

void app_main(void)
{
    /* First: drive PUMP_EN low before anything else (FW ADR-007). */
    ESP_ERROR_CHECK(pump_init());
    ESP_LOGI(TAG, "Canopy %s starting", esp_app_get_description()->version);

    ESP_ERROR_CHECK(clock_init()); /* restores the clock after a reset other than a power cut */
    /* Before anything writes a record. If the log cannot be opened the C6 carries on
     * without it and Status raises *log unavailable* (FW task 4.6, System ADR-012):
     * watering, the LEDs and BLE matter more than the log. */
    esp_err_t lerr = flashlog_init();
    if (lerr == ESP_ERR_NO_MEM) {
        ESP_ERROR_CHECK(lerr);
    }
    flashlog_set_time_source(clock_log_time);
    if (flashlog_available()) {
        log_boot();
    }

    /* Starts NVS too (erasing it if unusable, System ADR-010): before BLE, which keeps
     * bonds there. Writes its own records (a settings reset), so after the boot record. */
    ESP_ERROR_CHECK(settings_init());
    ESP_ERROR_CHECK(leds_init());
    ESP_ERROR_CHECK(ir_init());
    ESP_ERROR_CHECK(moisture_init());
    ESP_ERROR_CHECK(app_start()); /* the watering cycle, the readings and the RGB LED */
    ESP_ERROR_CHECK(button_start(app_on_gesture, app_button_swallow));
    ESP_ERROR_CHECK(canopy_ble_start());

    /* Log before the REPL starts: its prompt and the terminal probe
     * (linenoiseProbe, about 0.5 s) would otherwise interleave with this line. */
    ESP_LOGI(TAG, "Boot complete");
    ESP_ERROR_CHECK(app_console_start());
}
