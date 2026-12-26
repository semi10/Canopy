/*
 * Canopy firmware entry point.
 * Phase 1-2: hardware bring-up from the debug console; minute moisture sampling. Behaviour: System/OVERVIEW.md.
 */
#include "app_console.h"
#include "button.h"
#include "canopy_ble.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "ir.h"
#include "moisture.h"
#include "leds.h"
#include "pump.h"
#include "sampler.h"
#include "settings.h"

static const char *TAG = "canopy";

/* Bring-up (task 1.6): log each gesture. The watering logic takes over in Phase 3. */
static void on_gesture(gesture_t g)
{
    ESP_LOGI(TAG, "Button: %s", gesture_name(g));
}

void app_main(void)
{
    /* First: drive PUMP_EN low before anything else (FW ADR-007). */
    ESP_ERROR_CHECK(pump_init());
    ESP_LOGI(TAG, "Canopy %s starting", esp_app_get_description()->version);

    /* Starts NVS too (erasing it if unusable, System ADR-010): before BLE, which keeps bonds there. */
    ESP_ERROR_CHECK(settings_init());
    ESP_ERROR_CHECK(leds_init());
    ESP_ERROR_CHECK(ir_init());
    ESP_ERROR_CHECK(moisture_init());
    ESP_ERROR_CHECK(sampler_start()); /* minute moisture readings drive the RGB LED */
    ESP_ERROR_CHECK(button_start(on_gesture));
    ESP_ERROR_CHECK(canopy_ble_start());

    /* Log before the REPL starts: its prompt and the terminal probe
     * (linenoiseProbe, about 0.5 s) would otherwise interleave with this line. */
    ESP_LOGI(TAG, "Boot complete");
    ESP_ERROR_CHECK(app_console_start());
}
