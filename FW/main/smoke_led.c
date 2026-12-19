#include "smoke_led.h"

#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "leds.h"

#define STEP_MS     500
#define BRIGHTNESS  32   /* of 255: the bare WS2812 is glaring at full power */

static const char *TAG = "smoke";

static const uint8_t k_colours[][3] = {
    {BRIGHTNESS, 0, 0},                    /* red */
    {0, BRIGHTNESS, 0},                    /* green */
    {0, 0, BRIGHTNESS},                    /* blue */
    {BRIGHTNESS, BRIGHTNESS, BRIGHTNESS},  /* white */
};
#define N_COLOURS (sizeof(k_colours) / sizeof(k_colours[0]))

static SemaphoreHandle_t s_lock;  /* guards s_cycling and the LED it controls */
static bool s_cycling = true;

static void cycle_task(void *arg)
{
    size_t i = 0;
    for (;;) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_cycling) {
            leds_rgb_set(k_colours[i][0], k_colours[i][1], k_colours[i][2]);
            i = (i + 1) % N_COLOURS;
        }
        xSemaphoreGive(s_lock);
        vTaskDelay(pdMS_TO_TICKS(STEP_MS));
    }
}

esp_err_t smoke_led_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "no mutex");
    ESP_RETURN_ON_ERROR(leds_rgb_init(), TAG, "leds init");
    ESP_RETURN_ON_FALSE(xTaskCreate(cycle_task, "smoke_led", 2048, NULL, 3, NULL) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}

esp_err_t smoke_led_set(uint8_t r, uint8_t g, uint8_t b)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cycling = false;
    esp_err_t err = leds_rgb_set(r, g, b);
    xSemaphoreGive(s_lock);
    return err;
}

void smoke_led_cycle(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cycling = true;
    xSemaphoreGive(s_lock);
}
