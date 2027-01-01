/*
 * IR LED on GPIO3: RMT transmit with a 38 kHz carrier (FW task 1.9).
 * Frames are raw mark/space lists in microseconds (see ir_codec.h).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define IR_CARRIER_HZ 38000
#define IR_CARRIER_DUTY 0.33f

/* Longest frame ir_send_raw accepts, in RMT symbols (two durations each). */
#define IR_MAX_SYMBOLS 512

esp_err_t ir_init(void);

/* Send one frame and return when it has been sent. Thread-safe.
 * ESP_ERR_INVALID_ARG if the frame is empty, has a zero duration or is too long. */
esp_err_t ir_send_raw(const uint32_t *raw_us, size_t n);

/* Send an AC frame from its code (ir_electra.h), about 0.2 s. Thread-safe. */
esp_err_t ir_send_electra(uint64_t code);
