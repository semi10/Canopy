/* IR LED transmit through RMT (see ir.h). */
#include "ir.h"

#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "ir_codec.h"
#include "ir_electra.h"

static const char *TAG = "ir";

#define IR_GPIO 3
#define IR_RES_HZ 1000000 /* 1 tick = 1 us, matching the raw durations */

/* The IR LED is on while GPIO3 is high (confirmed with a receiver in task 1.9):
 * the carrier is put on the high level and the line idles low. */

static rmt_channel_handle_t s_chan;
static rmt_encoder_handle_t s_copy;
static SemaphoreHandle_t s_lock;
static ir_symbol_t s_sym[IR_MAX_SYMBOLS];
static rmt_symbol_word_t s_words[IR_MAX_SYMBOLS];

esp_err_t ir_init(void)
{
    const rmt_tx_channel_config_t cfg = {
        .gpio_num = IR_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = IR_RES_HZ,
        .mem_block_symbols = 48, /* one memory block; longer frames are refilled by the driver */
        .trans_queue_depth = 1,
        .flags.init_level = 0,
    };
    ESP_RETURN_ON_ERROR(rmt_new_tx_channel(&cfg, &s_chan), TAG, "tx channel");

    const rmt_carrier_config_t carrier = {
        .frequency_hz = IR_CARRIER_HZ,
        .duty_cycle = IR_CARRIER_DUTY,
    };
    ESP_RETURN_ON_ERROR(rmt_apply_carrier(s_chan, &carrier), TAG, "carrier");

    const rmt_copy_encoder_config_t copy_cfg = {};
    ESP_RETURN_ON_ERROR(rmt_new_copy_encoder(&copy_cfg, &s_copy), TAG, "encoder");
    ESP_RETURN_ON_ERROR(rmt_enable(s_chan), TAG, "enable");

    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "mutex");

    ESP_LOGI(TAG, "IR ready (GPIO%d, %d Hz carrier, %d %% duty)", IR_GPIO, IR_CARRIER_HZ,
             (int)(IR_CARRIER_DUTY * 100 + 0.5f));
    return ESP_OK;
}

esp_err_t ir_send_raw(const uint32_t *raw_us, size_t n)
{
    ESP_RETURN_ON_FALSE(s_chan, ESP_ERR_INVALID_STATE, TAG, "not initialised");

    uint64_t total_us = 0;
    for (size_t k = 0; k < n; k++) {
        total_us += raw_us[k];
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    size_t count = ir_raw_to_symbols(raw_us, n, s_sym, IR_MAX_SYMBOLS);
    if (count == 0) {
        err = ESP_ERR_INVALID_ARG;
    } else {
        for (size_t i = 0; i < count; i++) {
            s_words[i] = (rmt_symbol_word_t){
                .duration0 = s_sym[i].d0, .level0 = s_sym[i].l0,
                .duration1 = s_sym[i].d1, .level1 = s_sym[i].l1,
            };
        }
        const rmt_transmit_config_t tx = {.loop_count = 0, .flags.eot_level = 0};
        err = rmt_transmit(s_chan, s_copy, s_words, count * sizeof(s_words[0]), &tx);
        if (err == ESP_OK) {
            /* s_words must stay untouched until the hardware has sent it all. */
            int timeout_ms = (int)(total_us / 1000) + 100;
            err = rmt_tx_wait_all_done(s_chan, timeout_ms);
        }
    }
    xSemaphoreGive(s_lock);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "send failed: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t ir_send_electra(uint64_t code)
{
    uint32_t raw[IR_ELECTRA_RAW_MAX];
    return ir_send_raw(raw, ir_electra_encode(code, raw));
}
