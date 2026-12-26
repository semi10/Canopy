#include "leds.h"

#include <stdbool.h>

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_color.h"
#include "led_strip.h"

/* Pin map: System/OVERVIEW.md */
#define RGB_PWR_GPIO   GPIO_NUM_19
#define RGB_DATA_GPIO  GPIO_NUM_20
#define BLUE_GPIO      GPIO_NUM_7
#define BLUE_ON_LEVEL  1             /* active high; confirmed on the board in task 1.7 */
#define RMT_RES_HZ     (10 * 1000 * 1000)

/* Blink half-periods: blue 2 Hz, fault 1 Hz. The task wakes at the shorter one. */
#define BLUE_HALF_MS   250
#define FAULT_HALF_MS  500
#define TICK_MS        BLUE_HALF_MS

typedef enum { RGB_OFF, RGB_COLOR, RGB_FAULT } rgb_mode_t;

static const char *TAG = "leds";
static led_strip_handle_t s_strip;
static TaskHandle_t s_task;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

/* Requested state, written by the setters, read by the task. */
static leds_blue_mode_t s_blue_mode = LEDS_BLUE_OFF;
static rgb_mode_t s_rgb_mode = RGB_OFF;
static led_rgb_t s_rgb_color;

static void wake_task(void)
{
    if (s_task != NULL) {
        xTaskNotifyGive(s_task);
    }
}

static void led_task(void *arg)
{
    bool blue_shown = false;
    led_rgb_t rgb_shown = { 0, 0, 0 };
    bool first = true;

    for (;;) {
        portENTER_CRITICAL(&s_mux);
        leds_blue_mode_t blue_mode = s_blue_mode;
        rgb_mode_t rgb_mode = s_rgb_mode;
        led_rgb_t color = s_rgb_color;
        portEXIT_CRITICAL(&s_mux);

        /* Blink phase from the uptime clock, so blinks stay even whatever wakes us. */
        int64_t ms = esp_timer_get_time() / 1000;
        bool blue = blue_mode == LEDS_BLUE_ON ||
                    (blue_mode == LEDS_BLUE_BLINK && (ms / BLUE_HALF_MS) % 2 == 0);
        led_rgb_t rgb = { 0, 0, 0 };
        if (rgb_mode == RGB_COLOR) {
            rgb = color;
        } else if (rgb_mode == RGB_FAULT && (ms / FAULT_HALF_MS) % 2 == 0) {
            rgb = (led_rgb_t){ LEDS_BRIGHTNESS, 0, 0 };
        }

        if (first || blue != blue_shown) {
            gpio_set_level(BLUE_GPIO, blue ? BLUE_ON_LEVEL : !BLUE_ON_LEVEL);
            blue_shown = blue;
        }
        if (first || rgb.r != rgb_shown.r || rgb.g != rgb_shown.g || rgb.b != rgb_shown.b) {
            esp_err_t err = led_strip_set_pixel(s_strip, 0, rgb.r, rgb.g, rgb.b);
            if (err == ESP_OK) {
                err = led_strip_refresh(s_strip);
            }
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "RGB update failed: %s", esp_err_to_name(err));
            }
            rgb_shown = rgb;
        }
        first = false;

        /* Sleep to the next tick boundary, or until a setter changes the mode. */
        int64_t now_ms = esp_timer_get_time() / 1000;
        uint32_t wait_ms = TICK_MS - (uint32_t)(now_ms % TICK_MS);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms) + 1);
    }
}

esp_err_t leds_init(void)
{
    ESP_RETURN_ON_FALSE(s_task == NULL, ESP_ERR_INVALID_STATE, TAG, "already initialised");

    const gpio_config_t out = {
        .pin_bit_mask = (1ULL << RGB_PWR_GPIO) | (1ULL << BLUE_GPIO),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&out), TAG, "gpio config");
    ESP_RETURN_ON_ERROR(gpio_set_level(BLUE_GPIO, !BLUE_ON_LEVEL), TAG, "blue off");
    ESP_RETURN_ON_ERROR(gpio_set_level(RGB_PWR_GPIO, 1), TAG, "RGB power on");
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

    BaseType_t ok = xTaskCreate(led_task, "leds", 2560, NULL, 2, &s_task);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");

    ESP_LOGI(TAG, "LEDs ready (RGB data GPIO%d, power GPIO%d; blue GPIO%d)",
             RGB_DATA_GPIO, RGB_PWR_GPIO, BLUE_GPIO);
    return ESP_OK;
}

void leds_blue_set(leds_blue_mode_t mode)
{
    portENTER_CRITICAL(&s_mux);
    s_blue_mode = mode;
    portEXIT_CRITICAL(&s_mux);
    wake_task();
}

static void set_rgb(rgb_mode_t mode, led_rgb_t color)
{
    portENTER_CRITICAL(&s_mux);
    s_rgb_mode = mode;
    s_rgb_color = color;
    portEXIT_CRITICAL(&s_mux);
    wake_task();
}

void leds_rgb_off(void)
{
    set_rgb(RGB_OFF, (led_rgb_t){ 0, 0, 0 });
}

void leds_rgb_color(uint8_t r, uint8_t g, uint8_t b)
{
    set_rgb(RGB_COLOR, (led_rgb_t){ r, g, b });
}

void leds_rgb_moisture(uint8_t percent, uint8_t critical)
{
    set_rgb(RGB_COLOR, led_color_moisture(percent, critical, LEDS_YELLOW_PERCENT, LEDS_BRIGHTNESS,
                                          LEDS_GREEN_SCALE));
}

void leds_rgb_no_reading(void)
{
    set_rgb(RGB_COLOR, (led_rgb_t){ LEDS_WHITE_LEVEL, LEDS_WHITE_LEVEL, LEDS_WHITE_LEVEL });
}

void leds_rgb_fault(void)
{
    set_rgb(RGB_FAULT, (led_rgb_t){ 0, 0, 0 });
}
