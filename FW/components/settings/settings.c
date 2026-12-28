/* Settings in NVS (see settings.h). */
#include "settings.h"

#include <stdarg.h>
#include <stdio.h>

#include "esp_check.h"
#include "esp_log.h"
#include "flashlog.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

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
static bool s_lost_at_boot;

/* The record of a stored change (FW ADR-009, amended in the Phase 4 brainstorm): the
 * settings module writes its own, after the NVS write succeeded (PROTOCOL.md, Log record). */
static void log_setting(setting_id_t id, uint16_t value)
{
    esp_err_t err;
    if (id == SETTING_CAL_DRY_MV || id == SETTING_CAL_WET_MV) {
        uint32_t wet = id == SETTING_CAL_WET_MV ? 1u : 0u;
        err = flashlog_append(FLASHLOG_CALIBRATION, 0, wet | ((uint32_t)value << 16), NULL);
    } else {
        err = flashlog_append(FLASHLOG_SETTING, 0, (uint32_t)id | ((uint32_t)value << 16), NULL);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Writing the log record of %s failed: %s", setting_info(id)->key,
                 esp_err_to_name(err));
    }
}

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
    s_lost_at_boot = erased || lost;
    if (erased || lost) {
        esp_err_t lerr = flashlog_append(FLASHLOG_SETTINGS_RESET, 0, erased ? 1u : 0u, NULL);
        if (lerr != ESP_OK) {
            ESP_LOGE(TAG, "Writing the settings reset record failed: %s", esp_err_to_name(lerr));
        }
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
            if (write_key(key, s_cur.v[i]) == ESP_OK) { /* so it is not reported again on every boot */
                log_setting((setting_id_t)i, s_cur.v[i]);
            }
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
    bool changed = s_cur.v[id] != value;
    s_cur = next;
    if (changed) {
        log_setting(id, value);
    }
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

esp_err_t settings_change(const settings_t *want, uint32_t mask, settings_err_t *rule,
                          setting_id_t *bad, uint16_t *limit)
{
    *rule = SETTINGS_OK;
    *bad = SETTING_COUNT;
    *limit = 0;
    if (mask & (1u << SETTING_CAL_DRY_MV | 1u << SETTING_CAL_WET_MV)) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const settings_t old = s_cur;
    settings_t next;
    *rule = settings_check_change(&old, want, mask, &next, bad);
    esp_err_t err = ESP_OK;
    if (*rule != SETTINGS_OK) {
        *limit = settings_limit(&next, *rule, *bad);
        err = ESP_ERR_INVALID_ARG;
    } else {
        /* A power cut between two keys leaves a mix that passes the rules (FW ADR-008). */
        setting_id_t order[SETTING_COUNT];
        int n = settings_change_order(&old, &next, order);
        int done = 0;
        while (done < n && err == ESP_OK) {
            setting_id_t id = order[done];
            err = write_key(setting_info(id)->key, next.v[id]);
            done += err == ESP_OK;
        }
        if (err != ESP_OK) { /* none: put back what was written, the last one first */
            ESP_LOGE(TAG, "Storing the settings failed: %s", esp_err_to_name(err));
            while (done-- > 0) {
                setting_id_t id = order[done];
                if (write_key(setting_info(id)->key, old.v[id]) != ESP_OK) {
                    ESP_LOGE(TAG, "%s could not be put back: it changes at the next boot",
                             setting_info(id)->key);
                }
            }
        } else {
            s_cur = next;
            for (int i = 0; i < n; i++) {
                log_setting(order[i], next.v[order[i]]);
                ESP_LOGI(TAG, "%s = %u", setting_info(order[i])->key, next.v[order[i]]);
            }
        }
    }
    xSemaphoreGive(s_lock);
    return err;
}

bool settings_lost_at_boot(void)
{
    return s_lost_at_boot;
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
