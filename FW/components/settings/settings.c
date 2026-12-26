/* Settings in NVS (see settings.h). */
#include "settings.h"

#include <stdarg.h>
#include <stdio.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "moisture.h"
#include "moisture_cal.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "pump.h"

static const char *TAG = "settings";

#define NAMESPACE "settings"
#define KEY_RESET_FLAG "reset_flag" /* not a setting: set after an erase */
/* Not a setting either: written once the settings exist. Missing at boot means they
 * were lost (NVS erased, or corrupt pages that NVS dropped by itself) or never set
 * (a new C6); either way the settings reset flag is raised (System ADR-010). */
#define KEY_MARKER "marker"

static SemaphoreHandle_t s_lock;
static settings_t s_cur;
static nvs_handle_t s_nvs;
static bool s_reset_flag;

static void say(char *msg, size_t len, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(char *msg, size_t len, const char *fmt, ...)
{
    if (msg && len) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(msg, len, fmt, ap);
        va_end(ap);
    }
}

/* System ADR-010: if NVS can't be used, erase it and carry on. */
static esp_err_t start_nvs(bool *erased)
{
    *erased = false;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS unusable (%s): erasing it; settings, calibration and bonds are lost",
                 esp_err_to_name(err));
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "erase");
        err = nvs_flash_init();
        *erased = true;
    }
    return err;
}

static esp_err_t write_key(const char *key, uint16_t value)
{
    esp_err_t err = nvs_set_u16(s_nvs, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(s_nvs);
    }
    return err;
}

esp_err_t settings_init(void)
{
    bool erased;
    ESP_RETURN_ON_ERROR(start_nvs(&erased), TAG, "nvs init");
    ESP_RETURN_ON_ERROR(nvs_open(NAMESPACE, NVS_READWRITE, &s_nvs), TAG, "nvs open");
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "mutex");

    uint16_t marker;
    bool lost = nvs_get_u16(s_nvs, KEY_MARKER, &marker) == ESP_ERR_NVS_NOT_FOUND;
    if (lost && !erased) {
        ESP_LOGW(TAG, "No settings marker in NVS (a new C6, or NVS lost its data): "
                      "raising the settings reset flag");
    }
    if (erased || lost) {
        /* The flag first, then the marker: a power cut in between keeps the flag. */
        ESP_RETURN_ON_ERROR(write_key(KEY_RESET_FLAG, 1), TAG, "reset flag");
        ESP_RETURN_ON_ERROR(write_key(KEY_MARKER, 1), TAG, "marker");
    }
    uint16_t flag = 0;
    nvs_get_u16(s_nvs, KEY_RESET_FLAG, &flag); /* missing: 0 */
    s_reset_flag = flag != 0;

    settings_defaults(&s_cur);
    for (int i = 0; i < SETTING_COUNT; i++) {
        uint16_t v;
        esp_err_t err = nvs_get_u16(s_nvs, setting_info((setting_id_t)i)->key, &v);
        if (err == ESP_OK) {
            s_cur.v[i] = v;
        } else if (err != ESP_ERR_NVS_NOT_FOUND) {
            ESP_LOGW(TAG, "%s: %s, using the default", setting_info((setting_id_t)i)->key,
                     esp_err_to_name(err));
        }
    }
    uint32_t reset = settings_sanitize(&s_cur);
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (reset & (1u << i)) {
            const char *key = setting_info((setting_id_t)i)->key;
            ESP_LOGW(TAG, "%s was invalid: back to %u", key, s_cur.v[i]);
            write_key(key, s_cur.v[i]); /* so it is not reported again on every boot */
        }
    }

    ESP_LOGI(TAG, "Settings loaded%s", s_reset_flag ? " (settings reset flag raised)" : "");
    return ESP_OK;
}

void settings_get(settings_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_cur;
    xSemaphoreGive(s_lock);
}

uint16_t settings_value(setting_id_t id)
{
    if (id >= SETTING_COUNT) {
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint16_t v = s_cur.v[id];
    xSemaphoreGive(s_lock);
    return v;
}

/* Caller holds s_lock. */
static esp_err_t set_locked(setting_id_t id, uint16_t value, char *msg, size_t len)
{
    settings_t next = s_cur;
    setting_id_t bad;
    settings_err_t rule = settings_try_set(&next, id, value, &bad);
    if (rule != SETTINGS_OK) {
        if (msg && len) {
            settings_t tried = s_cur; /* explain with the refused value in place */
            if (id < SETTING_COUNT) {
                tried.v[id] = value;
            }
            settings_explain(&tried, rule, bad, msg, len);
        }
        return ESP_ERR_INVALID_ARG;
    }
    const char *key = setting_info(id)->key;
    esp_err_t err = write_key(key, value);
    if (err != ESP_OK) {
        say(msg, len, "%s not stored: %s", key, esp_err_to_name(err));
        return err;
    }
    s_cur = next;
    say(msg, len, "%s = %u", key, value);
    ESP_LOGI(TAG, "%s = %u", key, value);
    return ESP_OK;
}

esp_err_t settings_set(setting_id_t id, uint16_t value, char *msg, size_t msg_len)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = set_locked(id, value, msg, msg_len);
    xSemaphoreGive(s_lock);
    return err;
}

bool settings_reset_flag(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool f = s_reset_flag;
    xSemaphoreGive(s_lock);
    return f;
}

esp_err_t settings_clear_reset_flag(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = write_key(KEY_RESET_FLAG, 0);
    if (err == ESP_OK) {
        s_reset_flag = false;
    }
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t settings_calibrate(settings_cal_point_t which, char *msg, size_t msg_len)
{
    const char *name = which == SETTINGS_CAL_DRY ? "dry" : "wet";
    uint16_t mv[MOISTURE_CAL_SAMPLES];
    TickType_t next = xTaskGetTickCount();
    for (int i = 0; i < MOISTURE_CAL_SAMPLES; i++) {
        if (i > 0) {
            vTaskDelayUntil(&next, pdMS_TO_TICKS(1000));
        }
        /* The reading shifts while the pump runs (task 1.3): check before and after. */
        moisture_reading_t r;
        if (pump_running(NULL, NULL) || moisture_read(&r) != ESP_OK || pump_running(NULL, NULL)) {
            bool pumping = pump_running(NULL, NULL);
            say(msg, msg_len, "%s point not taken: %s", name,
                pumping ? "the pump is running" : "sensor read failed");
            return pumping ? ESP_ERR_INVALID_STATE : ESP_FAIL;
        }
        mv[i] = r.mv;
    }

    uint16_t point, spread;
    switch (moisture_cal_point(mv, MOISTURE_CAL_SAMPLES, &point, &spread)) {
    case MOISTURE_CAL_OK:
        break;
    case MOISTURE_CAL_SPREAD:
        say(msg, msg_len, "%s point not taken: readings spread %u mV (at most %u); keep the sensor still",
            name, spread, MOISTURE_CAL_MAX_SPREAD_MV);
        return ESP_ERR_INVALID_ARG;
    default:
        say(msg, msg_len, "%s point not taken: %u mV is outside %u-%u mV; is the sensor connected?",
            name, point, MOISTURE_VALID_MIN_MV, MOISTURE_VALID_MAX_MV);
        return ESP_ERR_INVALID_ARG;
    }

    setting_id_t id = which == SETTINGS_CAL_DRY ? SETTING_CAL_DRY_MV : SETTING_CAL_WET_MV;
    char why[120];
    esp_err_t err = settings_set(id, point, why, sizeof why);
    if (err == ESP_OK) {
        say(msg, msg_len, "%s point set: %u mV (readings spread %u mV)", name, point, spread);
    } else {
        say(msg, msg_len, "%s point (%u mV) not stored: %s", name, point, why);
    }
    return err;
}
