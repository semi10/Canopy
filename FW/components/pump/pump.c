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
static pump_on_stop_t s_on_stop;

static const char *end_name(pump_end_t end)
{
    switch (end) {
    case PUMP_END_TIME_UP: return "time up";
    case PUMP_END_STOPPED: return "stopped";
    case PUMP_END_GUARD:   return "guard";
    }
    return "?";
}

/* Caller holds s_lock. True if a run was on (then the caller reports its end). */
static bool pump_off_locked(pump_end_t end)
{
    gpio_set_level(PUMP_GPIO, !PUMP_ON_LEVEL);
    esp_timer_stop(s_timer); /* ESP_ERR_INVALID_STATE when it has already fired: fine */
    if (!s_running) {
        return false;
    }
    s_running = false;
    int64_t ran_ms = (esp_timer_get_time() - s_start_us) / 1000;
    ESP_LOGI(TAG, "Pump off (%s) after %lld ms", end_name(end), ran_ms);
    return true;
}

/* Take s_lock, stop, release, then report the end outside the lock. */
static void pump_off(pump_end_t end)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool ended = pump_off_locked(end);
    pump_on_stop_t cb = s_on_stop;
    xSemaphoreGive(s_lock);
    if (ended && cb) {
        cb(end);
    }
}

static void on_timer(void *arg)
{
    (void)arg;
    pump_off(PUMP_END_TIME_UP);
}

/* Second, independent stop: if the timer never fires, this does. It is watched
 * by the task watchdog, so if it hangs the chip resets, which also stops the
 * pump (the Watering Unit's pull-down holds PUMP_EN low during reset). */
static void guard_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    for (;;) {
        bool ended = false;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_running && esp_timer_get_time() > s_deadline_us + GUARD_GRACE_US) {
            ESP_LOGE(TAG, "Timer missed the stop: guard stops the pump");
            ended = pump_off_locked(PUMP_END_GUARD);
        }
        pump_on_stop_t cb = s_on_stop;
        xSemaphoreGive(s_lock);
        if (ended && cb) {
            cb(PUMP_END_GUARD); /* outside the lock, like pump_off() */
        }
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

    ESP_LOGI(TAG, "Pump ready (GPIO%d, off; at most %u ms a run)", PUMP_GPIO, PUMP_MAX_MS);
    return ESP_OK;
}

esp_err_t pump_run_ms(uint32_t ms)
{
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    ESP_RETURN_ON_FALSE(ms >= 1 && ms <= PUMP_MAX_MS, ESP_ERR_INVALID_ARG, TAG,
                        "%lu ms is outside 1-%u ms", (unsigned long)ms, PUMP_MAX_MS);

    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_running) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        uint64_t us = (uint64_t)ms * 1000u;
        err = esp_timer_start_once(s_timer, us); /* arm the stop before starting */
        if (err == ESP_OK) {
            s_start_us = esp_timer_get_time();
            s_deadline_us = s_start_us + (int64_t)us;
            s_running = true;
            gpio_set_level(PUMP_GPIO, PUMP_ON_LEVEL);
            ESP_LOGI(TAG, "Pump on for %lu ms", (unsigned long)ms);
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
    pump_off(PUMP_END_STOPPED);
}

void pump_set_on_stop(pump_on_stop_t cb)
{
    if (!s_lock) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_on_stop = cb;
    xSemaphoreGive(s_lock);
}

void pump_debug_drop_timer(void)
{
    if (!s_lock) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_running) {
        esp_timer_stop(s_timer);
        ESP_LOGW(TAG, "Stop timer cancelled (debug): the guard must stop this run");
    }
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
