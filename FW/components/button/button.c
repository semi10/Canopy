#include "button.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Pin map: System/OVERVIEW.md. Pressed pulls the pin low. */
#define BUTTON_GPIO   GPIO_NUM_9
#define POLL_MS       10

static const char *TAG = "button";
static TaskHandle_t s_task;
static button_cb_t s_cb;
static button_swallow_cb_t s_swallow;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000); /* wraps after 49.7 days: fine (ADR-004) */
}

static void button_task(void *arg)
{
    gesture_detector_t det;
    gesture_init(&det, now_ms());
    TickType_t wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(POLL_MS));
        bool pressed = gpio_get_level(BUTTON_GPIO) == 0;
        bool swallow = s_swallow != NULL && s_swallow();
        gesture_t g = gesture_update(&det, pressed, now_ms(), swallow);
        if (g != GESTURE_NONE) {
            ESP_LOGD(TAG, "%s", gesture_name(g));
            s_cb(g);
        }
    }
}

esp_err_t button_start(button_cb_t cb, button_swallow_cb_t swallow)
{
    ESP_RETURN_ON_FALSE(cb != NULL, ESP_ERR_INVALID_ARG, TAG, "no callback");
    ESP_RETURN_ON_FALSE(s_task == NULL, ESP_ERR_INVALID_STATE, TAG, "already started");
    s_cb = cb;
    s_swallow = swallow;

    const gpio_config_t in = {
        .pin_bit_mask = 1ULL << BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&in), TAG, "gpio config");

    BaseType_t ok = xTaskCreate(button_task, "button", 2560, NULL, 5, &s_task);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ESP_LOGI(TAG, "Button ready (GPIO%d)", BUTTON_GPIO);
    return ESP_OK;
}
