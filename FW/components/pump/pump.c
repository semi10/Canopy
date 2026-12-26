/* Watering Unit pump with a hard time limit (see pump.h, FW ADR-007). */
#include "pump.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "pump";

#define PUMP_GPIO 2
#define PUMP_ON_LEVEL 1
#define GUARD_PERIOD_MS 500
#define GUARD_GRACE_US 1000000 /* the guard steps in 1 s after the planned stop */

static SemaphoreHandle_t s_lock;
static esp_timer_handle_t s_timer;
static bool s_running;
static int64_t s_start_us;
static int64_t s_deadline_us;

/* Caller holds s_lock. */
static void pump_off_locked(const char *why)
{
    gpio_set_level(PUMP_GPIO, !PUMP_ON_LEVEL);
    esp_timer_stop(s_timer); /* ESP_ERR_INVALID_STATE when it has already fired: fine */
    if (s_running) {
        s_running = false;
        int64_t ran_ms = (esp_timer_get_time() - s_start_us) / 1000;
        ESP_LOGI(TAG, "Pump off (%s) after %lld ms", why, ran_ms);
    }
}

static void on_timer(void *arg)
{
    (void)arg;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    pump_off_locked("time up");
    xSemaphoreGive(s_lock);
}

/* Second, independent stop: if the timer never fires, this does. It is watched
 * by the task watchdog, so if it hangs the chip resets, which also stops the
 * pump (the Watering Unit's pull-down holds PUMP_EN low during reset). */
static void guard_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    for (;;) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_running && esp_timer_get_time() > s_deadline_us + GUARD_GRACE_US) {
            ESP_LOGE(TAG, "Timer missed the stop: guard stops the pump");
            pump_off_locked("guard");
        }
        xSemaphoreGive(s_lock);
        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(GUARD_PERIOD_MS));
    }
}

/* esp_restart() runs this before resetting. */
static void on_shutdown(void)
{
    gpio_set_level(PUMP_GPIO, !PUMP_ON_LEVEL);
}

esp_err_t pump_init(void)
{
    /* Level first, then output: the pin never drives high, even for a moment. */
    ESP_RETURN_ON_ERROR(gpio_set_level(PUMP_GPIO, !PUMP_ON_LEVEL), TAG, "level");
    const gpio_config_t out = {
        .pin_bit_mask = 1ULL << PUMP_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE, /* in addition to the unit's own 10 kΩ */
    };
    ESP_RETURN_ON_ERROR(gpio_config(&out), TAG, "gpio config");

    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "mutex");
    const esp_timer_create_args_t targs = {.callback = on_timer, .name = "pump_off"};
    ESP_RETURN_ON_ERROR(esp_timer_create(&targs, &s_timer), TAG, "timer");
    ESP_RETURN_ON_ERROR(esp_register_shutdown_handler(on_shutdown), TAG, "shutdown handler");

    BaseType_t ok = xTaskCreate(guard_task, "pump_guard", 2560, NULL, 6, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "guard task");

    ESP_LOGI(TAG, "Pump ready (GPIO%d, off; at most %d s a run)", PUMP_GPIO, PUMP_MAX_S);
    return ESP_OK;
}

esp_err_t pump_run(uint32_t seconds)
{
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    ESP_RETURN_ON_FALSE(seconds >= 1 && seconds <= PUMP_MAX_S, ESP_ERR_INVALID_ARG, TAG,
                        "%lu s is outside 1-%d s", (unsigned long)seconds, PUMP_MAX_S);

    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_running) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        uint64_t us = (uint64_t)seconds * 1000000u;
        err = esp_timer_start_once(s_timer, us); /* arm the stop before starting */
        if (err == ESP_OK) {
            s_start_us = esp_timer_get_time();
            s_deadline_us = s_start_us + (int64_t)us;
            s_running = true;
            gpio_set_level(PUMP_GPIO, PUMP_ON_LEVEL);
            ESP_LOGI(TAG, "Pump on for %lu s", (unsigned long)seconds);
        }
    }
    xSemaphoreGive(s_lock);
    return err;
}

void pump_stop(void)
{
    if (!s_lock) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    pump_off_locked("stopped");
    xSemaphoreGive(s_lock);
}

bool pump_running(uint32_t *elapsed_ms, uint32_t *planned_ms)
{
    if (!s_lock) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool running = s_running;
    if (elapsed_ms) {
        *elapsed_ms = running ? (uint32_t)((esp_timer_get_time() - s_start_us) / 1000) : 0;
    }
    if (planned_ms) {
        *planned_ms = running ? (uint32_t)((s_deadline_us - s_start_us) / 1000) : 0;
    }
    xSemaphoreGive(s_lock);
    return running;
}
