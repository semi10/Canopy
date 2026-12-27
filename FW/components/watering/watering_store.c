/* The watering state in NVS (see watering_store.h). */
#include "watering_store.h"

#include <stdio.h>

#include "esp_check.h"
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "watering_store";

#define NAMESPACE "watering"

#define KEY_MARKER "marker"

static nvs_handle_t s_nvs;
static bool s_marked;
static watering_saved_t s_stored; /* what NVS holds now */

static void run_key(char *key, size_t len, int i)
{
    snprintf(key, len, "run%d", i);
}

static esp_err_t get_u8(const char *key, bool *out)
{
    uint8_t v = 0;
    esp_err_t err = nvs_get_u8(s_nvs, key, &v);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    }
    *out = v != 0;
    return err;
}

esp_err_t watering_store_load(watering_saved_t *out)
{
    *out = (watering_saved_t){0};
    ESP_RETURN_ON_ERROR(nvs_open(NAMESPACE, NVS_READWRITE, &s_nvs), TAG, "open");
    ESP_RETURN_ON_ERROR(get_u8("fault", &out->fault), TAG, "fault");
    ESP_RETURN_ON_ERROR(get_u8("warning", &out->warning), TAG, "warning");
    ESP_RETURN_ON_ERROR(get_u8("check_due", &out->check_due), TAG, "check_due");
    for (int i = 0; i < WATERING_RUN_SLOTS; i++) {
        char key[8];
        run_key(key, sizeof key, i);
        esp_err_t err = nvs_get_u32(s_nvs, key, &out->run[i]);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            out->run[i] = WATERING_RUN_EMPTY;
        } else {
            ESP_RETURN_ON_ERROR(err, TAG, "%s", key);
        }
    }
    uint8_t marker;
    esp_err_t err = nvs_get_u8(s_nvs, KEY_MARKER, &marker);
    ESP_RETURN_ON_FALSE(err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND, err, TAG, "marker");
    s_marked = err == ESP_OK;
    out->lost = !s_marked;
    s_stored = *out;
    return ESP_OK;
}

esp_err_t watering_store_save(const watering_saved_t *s)
{
    ESP_RETURN_ON_FALSE(s_nvs != 0, ESP_ERR_INVALID_STATE, TAG, "not loaded");
    /* nvs_set_* writes each key at once, so a power cut can fall between two keys.
     * The runs go first: a cut then leaves a counted run that never started (it can
     * delay watering), never a check due for a run that was not counted. */
    for (int i = 0; i < WATERING_RUN_SLOTS; i++) {
        if (s->run[i] != s_stored.run[i]) {
            char key[8];
            run_key(key, sizeof key, i);
            ESP_RETURN_ON_ERROR(nvs_set_u32(s_nvs, key, s->run[i]), TAG, "%s", key);
        }
    }
    if (s->fault != s_stored.fault) {
        ESP_RETURN_ON_ERROR(nvs_set_u8(s_nvs, "fault", s->fault), TAG, "fault");
    }
    if (s->warning != s_stored.warning) {
        ESP_RETURN_ON_ERROR(nvs_set_u8(s_nvs, "warning", s->warning), TAG, "warning");
    }
    if (s->check_due != s_stored.check_due) {
        ESP_RETURN_ON_ERROR(nvs_set_u8(s_nvs, "check_due", s->check_due), TAG, "check_due");
    }
    if (!s_marked) {
        ESP_RETURN_ON_ERROR(nvs_set_u8(s_nvs, KEY_MARKER, 1), TAG, "marker");
    }
    ESP_RETURN_ON_ERROR(nvs_commit(s_nvs), TAG, "commit");
    s_marked = true;
    s_stored = *s;
    return ESP_OK;
}
