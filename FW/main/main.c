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

    /* Log before the REPL starts: its prompt and the terminal probe
     * (linenoiseProbe, about 0.5 s) would otherwise interleave with this line. */
    ESP_LOGI(TAG, "Boot complete");
    ESP_ERROR_CHECK(app_console_start());
}
