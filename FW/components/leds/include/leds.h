/*
 * leds: NanoC6 status LEDs.
 *
 * RGB: one WS2812 on GPIO20, powered through GPIO19 (must be high).
 * The blue LED on GPIO7 is added in FW task 1.7.
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Power the RGB LED and set up its RMT driver. LED starts off. Call once. */
esp_err_t leds_rgb_init(void);

/** Set the RGB LED colour (0-255 per channel). Thread-safe. */
esp_err_t leds_rgb_set(uint8_t r, uint8_t g, uint8_t b);

#ifdef __cplusplus
}
#endif
