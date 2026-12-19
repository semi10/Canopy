#include "leds.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "led_strip.h"

/* Pin map: System/OVERVIEW.md */
#define RGB_PWR_GPIO   GPIO_NUM_19
#define RGB_DATA_GPIO  GPIO_NUM_20
#define RMT_RES_HZ     (10 * 1000 * 1000)

static const char *TAG = "leds";
static led_strip_handle_t s_strip;
static SemaphoreHandle_t s_lock;

esp_err_t leds_rgb_init(void)
{
    ESP_RETURN_ON_FALSE(s_strip == NULL, ESP_ERR_INVALID_STATE, TAG, "already initialised");

    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "no mutex");

    const gpio_config_t pwr = {
        .pin_bit_mask = 1ULL << RGB_PWR_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&pwr), TAG, "power pin config");
    ESP_RETURN_ON_ERROR(gpio_set_level(RGB_PWR_GPIO, 1), TAG, "power pin high");
    vTaskDelay(pdMS_TO_TICKS(10)); /* let the WS2812 supply settle */

    const led_strip_config_t strip_cfg = {
        .strip_gpio_num = RGB_DATA_GPIO,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    const led_strip_rmt_config_t rmt_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RMT_RES_HZ,
    };
    ESP_RETURN_ON_ERROR(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip), TAG, "led_strip");
    ESP_RETURN_ON_ERROR(led_strip_clear(s_strip), TAG, "clear");

    ESP_LOGI(TAG, "RGB LED ready (data GPIO%d, power GPIO%d)", RGB_DATA_GPIO, RGB_PWR_GPIO);
    return ESP_OK;
}

esp_err_t leds_rgb_set(uint8_t r, uint8_t g, uint8_t b)
{
    ESP_RETURN_ON_FALSE(s_strip, ESP_ERR_INVALID_STATE, TAG, "not initialised");

    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = led_strip_set_pixel(s_strip, 0, r, g, b);
    if (err == ESP_OK) {
        err = led_strip_refresh(s_strip);
    }
    xSemaphoreGive(s_lock);
    return err;
}
