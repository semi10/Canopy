/*
 * Canopy firmware entry point.
 * Phase 0: RGB smoke test + debug console. Behaviour: System/OVERVIEW.md.
 */
#include "app_console.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "smoke_led.h"

static const char *TAG = "canopy";

void app_main(void)
{
    ESP_LOGI(TAG, "Canopy %s starting", esp_app_get_description()->version);

    ESP_ERROR_CHECK(smoke_led_start());
    ESP_ERROR_CHECK(app_console_start());

    ESP_LOGI(TAG, "Ready. Type 'help' for commands.");
}
