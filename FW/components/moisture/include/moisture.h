/*
 * Moisture sensor (Watering Unit analog output) on GPIO1, ADC1 channel 1 at
 * 12 dB, in calibrated millivolts (FW ADR-006). Higher is drier.
 */
#pragma once

#include <stdint.h>

#include "esp_err.h"

#define MOISTURE_SAMPLES 32 /* one per FreeRTOS tick: a reading spans about 320 ms */
#define MOISTURE_TRIM 4     /* lowest and highest samples dropped before averaging */

typedef struct {
    uint16_t mv;     /* trimmed mean */
    uint16_t min_mv; /* lowest and highest of all samples, to show the noise */
    uint16_t max_mv;
} moisture_reading_t;

esp_err_t moisture_init(void);

/* Take one averaged reading (blocks about 320 ms). Thread-safe. */
esp_err_t moisture_read(moisture_reading_t *out);
