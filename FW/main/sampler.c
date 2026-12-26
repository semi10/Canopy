#include "sampler.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "leds.h"
#include "moisture.h"
#include "pump.h"
#include "settings.h"

#define PUMP_POLL_MS 200

static const char *TAG = "sampler";
static TaskHandle_t s_task;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static sampler_sample_t s_last; /* guarded by s_mux */
static bool s_led_manual;       /* guarded by s_mux */

static bool has_pct(const sampler_sample_t *s)
{
    return s->taken && s->read_ok && s->status == MOISTURE_PCT_OK;
}

/* Show a sample on the RGB LED, unless the `led` commands own it. */
static void show(const sampler_sample_t *s)
{
    portENTER_CRITICAL(&s_mux);
    bool manual = s_led_manual;
    portEXIT_CRITICAL(&s_mux);
    if (manual || !s->taken) {
        return;
    }
    if (has_pct(s)) {
        leds_rgb_moisture(s->pct, (uint8_t)settings_value(SETTING_CRIT_PCT));
    } else {
        leds_rgb_no_reading();
    }
}

static const char *describe(const sampler_sample_t *s)
{
    if (!s->read_ok) {
        return "read failed";
    }
    switch (s->status) {
    case MOISTURE_PCT_OK:             return "ok";
    case MOISTURE_PCT_NOT_CALIBRATED: return "not calibrated";
    case MOISTURE_PCT_OUT_OF_RANGE:   return "sensor out of range";
    }
    return "?";
}

/* Return when the pump is off and has been off for SAMPLER_AFTER_PUMP_MS. */
static void wait_for_pump(void)
{
    bool waited = false;
    for (;;) {
        if (pump_running(NULL, NULL)) {
            waited = true;
            vTaskDelay(pdMS_TO_TICKS(PUMP_POLL_MS));
        } else if (waited) {
            waited = false; /* then check again: it may have started meanwhile */
            vTaskDelay(pdMS_TO_TICKS(SAMPLER_AFTER_PUMP_MS));
        } else {
            return;
        }
    }
}

/* One reading, retried if the pump started while it was being taken. */
static void take_sample(void)
{
    sampler_sample_t s = { .taken = true };
    moisture_reading_t r;
    esp_err_t err;
    for (;;) {
        wait_for_pump();
        s.at_us = esp_timer_get_time();
        err = moisture_read(&r);
        if (!pump_running(NULL, NULL)) {
            break;
        }
    }

    if (err == ESP_OK) {
        s.read_ok = true;
        s.mv = r.mv;
        settings_t cfg; /* one copy, so dry and wet come from the same calibration */
        settings_get(&cfg);
        s.status = moisture_percent(r.mv, cfg.v[SETTING_CAL_DRY_MV], cfg.v[SETTING_CAL_WET_MV],
                                    &s.pct);
    } else {
        ESP_LOGW(TAG, "Moisture read failed: %s", esp_err_to_name(err));
    }
    s.next_us = s.at_us + (int64_t)SAMPLER_PERIOD_MS * 1000;

    portENTER_CRITICAL(&s_mux);
    sampler_sample_t prev = s_last;
    s_last = s;
    portEXIT_CRITICAL(&s_mux);

    /* Log a change at info, an unchanged reading only at debug (one a minute). */
    bool changed = !prev.taken || prev.read_ok != s.read_ok || prev.status != s.status ||
                   (has_pct(&s) && prev.pct != s.pct);
    if (has_pct(&s)) {
        ESP_LOG_LEVEL_LOCAL(changed ? ESP_LOG_INFO : ESP_LOG_DEBUG, TAG, "Moisture %u %% (%u mV)",
                            s.pct, s.mv);
    } else {
        ESP_LOG_LEVEL_LOCAL(changed ? ESP_LOG_INFO : ESP_LOG_DEBUG, TAG, "No valid %%: %s (%u mV)",
                            describe(&s), s.mv);
    }
    show(&s);
}

static void sampler_task(void *arg)
{
    int64_t next_us = 0; /* first reading at once */
    for (;;) {
        int64_t now = esp_timer_get_time();
        if (now < next_us) {
            uint32_t wait_ms = (uint32_t)((next_us - now + 999) / 1000);
            if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms) + 1) == 0) {
                continue; /* timed out: check the time again */
            }
        }
        take_sample();
        sampler_sample_t s;
        sampler_last(&s);
        next_us = s.next_us;
    }
}

esp_err_t sampler_start(void)
{
    ESP_RETURN_ON_FALSE(s_task == NULL, ESP_ERR_INVALID_STATE, TAG, "already started");
    BaseType_t ok = xTaskCreate(sampler_task, "sampler", 3072, NULL, 3, &s_task);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ESP_LOGI(TAG, "Sampling moisture every %u s for the RGB LED", SAMPLER_PERIOD_MS / 1000);
    return ESP_OK;
}

void sampler_poke(void)
{
    if (s_task != NULL) {
        xTaskNotifyGive(s_task);
    }
}

void sampler_last(sampler_sample_t *out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_last;
    portEXIT_CRITICAL(&s_mux);
}

void sampler_led_manual(bool manual)
{
    portENTER_CRITICAL(&s_mux);
    s_led_manual = manual;
    portEXIT_CRITICAL(&s_mux);
    if (!manual) {
        sampler_sample_t s;
        sampler_last(&s);
        show(&s);
    }
}
