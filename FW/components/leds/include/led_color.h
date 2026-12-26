/*
 * led_color: moisture-to-colour mapping for the RGB LED (System OVERVIEW, LEDs).
 * Pure logic, no ESP-IDF headers (FW ADR-005), so it is unit-tested on the PC.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t r, g, b;
} led_rgb_t;

/**
 * Colour for a moisture reading: green at 100 %, yellow at the `yellow` level,
 * red at or below the critical level, at the given brightness (0-255). The hue
 * moves evenly within each half (green to yellow, yellow to red). If `yellow`
 * is not between critical and 100 %, yellow falls halfway between them.
 * green_scale (0-100 %) dims the green channel only: a WS2812's green looks much
 * brighter than its red, so without it the green-to-yellow half looks all green.
 * Values above 100 % count as 100 %. A critical level of 100 % or more gives red.
 */
led_rgb_t led_color_moisture(uint8_t percent, uint8_t critical, uint8_t yellow,
                             uint8_t brightness, uint8_t green_scale);

#ifdef __cplusplus
}
#endif
