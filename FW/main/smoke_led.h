/*
 * Phase 0 smoke test (FW task 0.4): the RGB LED cycles colours until a
 * console `led` command takes over. Replaced by the real LED logic in task 1.8.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/** Init the RGB LED and start the colour cycle task. */
esp_err_t smoke_led_start(void);

/** Stop cycling and show a fixed colour. */
esp_err_t smoke_led_set(uint8_t r, uint8_t g, uint8_t b);

/** Resume the colour cycle. */
void smoke_led_cycle(void);
