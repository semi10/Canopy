/* Moisture sensor ADC reads (see moisture.h). */
#include "moisture.h"

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mv_filter.h"

static const char *TAG = "moisture";

#define MOIST_UNIT ADC_UNIT_1
#define MOIST_CHAN ADC_CHANNEL_1 /* GPIO1, Grove white */
#define MOIST_ATTEN ADC_ATTEN_DB_12

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static SemaphoreHandle_t s_lock;

esp_err_t moisture_init(void)
{
    const adc_oneshot_unit_init_cfg_t unit = {.unit_id = MOIST_UNIT};
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit, &s_adc), TAG, "adc unit");

    const adc_oneshot_chan_cfg_t chan = {.atten = MOIST_ATTEN, .bitwidth = ADC_BITWIDTH_DEFAULT};
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(s_adc, MOIST_CHAN, &chan), TAG, "adc channel");

    /* Factory calibration from eFuse: without it there are no millivolts (ADR-006). */
    const adc_cali_curve_fitting_config_t cali = {
        .unit_id = MOIST_UNIT, .chan = MOIST_CHAN, .atten = MOIST_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(adc_cali_create_scheme_curve_fitting(&cali, &s_cali), TAG, "adc calibration");

    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "mutex");

    ESP_LOGI(TAG, "Moisture ready (GPIO1, ADC1 channel 1, 12 dB, calibrated)");
    return ESP_OK;
}

esp_err_t moisture_read(moisture_reading_t *out)
{
    ESP_RETURN_ON_FALSE(s_adc && out, ESP_ERR_INVALID_STATE, TAG, "not initialised");

    uint16_t mv[MOISTURE_SAMPLES];
    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < MOISTURE_SAMPLES && err == ESP_OK; i++) {
        int voltage = 0;
        err = adc_oneshot_get_calibrated_result(s_adc, s_cali, MOIST_CHAN, &voltage);
        mv[i] = (uint16_t)(voltage < 0 ? 0 : voltage);
        if (i + 1 < MOISTURE_SAMPLES) {
            vTaskDelay(1); /* spread the samples over about 16 mains periods */
        }
    }
    xSemaphoreGive(s_lock);
    ESP_RETURN_ON_ERROR(err, TAG, "adc read");

    out->mv = mv_trimmed_mean(mv, MOISTURE_SAMPLES, MOISTURE_TRIM); /* sorts mv */
    out->min_mv = mv[0];
    out->max_mv = mv[MOISTURE_SAMPLES - 1];
    return ESP_OK;
}
