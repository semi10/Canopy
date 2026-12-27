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
#include "flashlog.h"
#include "ir.h"
#include "moisture.h"
#include "leds.h"
#include "pump.h"
#include "app.h"
#include "settings.h"

static const char *TAG = "canopy";

void app_main(void)
{
    /* First: drive PUMP_EN low before anything else (FW ADR-007). */
    ESP_ERROR_CHECK(pump_init());
    ESP_LOGI(TAG, "Canopy %s starting", esp_app_get_description()->version);

    /* Starts NVS too (erasing it if unusable, System ADR-010): before BLE, which keeps bonds there. */
    ESP_ERROR_CHECK(settings_init());
    ESP_ERROR_CHECK(clock_init()); /* restores the clock after a reset other than a power cut */
    ESP_ERROR_CHECK(flashlog_init()); /* before anything writes a record */
    flashlog_set_time_source(clock_log_time);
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
