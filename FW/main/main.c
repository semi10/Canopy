/*
 * Canopy firmware entry point.
 * Phase 1: hardware bring-up from the debug console. Behaviour: System/OVERVIEW.md.
 */
#include "app_console.h"
#include "button.h"
#include "canopy_ble.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "ir.h"
#include "moisture.h"
#include "leds.h"
#include "nvs_flash.h"
#include "pump.h"

static const char *TAG = "canopy";

/* Bring-up (task 1.6): log each gesture. The watering logic takes over in Phase 3. */
static void on_gesture(gesture_t g)
{
    ESP_LOGI(TAG, "Button: %s", gesture_name(g));
}

static void init_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        /* Only after a layout change or a newer NVS format: settings and bonds are lost. */
        ESP_LOGW(TAG, "NVS unusable (%s), erasing it", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

void app_main(void)
{
    /* First: drive PUMP_EN low before anything else (FW ADR-007). */
    ESP_ERROR_CHECK(pump_init());
    ESP_LOGI(TAG, "Canopy %s starting", esp_app_get_description()->version);

    init_nvs();
    ESP_ERROR_CHECK(leds_init());
    ESP_ERROR_CHECK(ir_init());
    ESP_ERROR_CHECK(moisture_init());
    ESP_ERROR_CHECK(button_start(on_gesture));
    ESP_ERROR_CHECK(canopy_ble_start());

    /* Log before the REPL starts: its prompt and the terminal probe
     * (linenoiseProbe, about 0.5 s) would otherwise interleave with this line. */
    ESP_LOGI(TAG, "Boot complete");
    ESP_ERROR_CHECK(app_console_start());
}
