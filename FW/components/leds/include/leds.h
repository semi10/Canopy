/*
 * leds: NanoC6 status LEDs (System OVERVIEW, LEDs; FW tasks 1.7, 1.8).
 *
 * RGB: one WS2812 on GPIO20, powered through GPIO19 (must be high).
 * Blue: plain LED on GPIO7.
 * One low-priority task drives both, so blinking needs no caller. Every
 * setter is thread-safe and takes effect at once. Both LEDs start off.
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Default brightness (0-255) for the moisture gradient and the fault blink. */
#define LEDS_BRIGHTNESS 100

/** Moisture % shown as yellow in the gradient (task 1.8, Semion's choice). */
#define LEDS_YELLOW_PERCENT 80

/** Green scale for the gradient, % (see led_color.h). 50 gives a clean yellow at the
 *  midpoint seen head-on (task 1.8); from the side the LED looks greener. */
#define LEDS_GREEN_SCALE 50

/** Level (0-255, each of R, G and B) of the steady dim white shown while there is
 *  no valid % (System ADR-010): well below LEDS_BRIGHTNESS, so it reads as waiting. */
#define LEDS_WHITE_LEVEL 16

typedef enum {
    LEDS_BLUE_OFF,
    LEDS_BLUE_ON,      /* a device is connected */
    LEDS_BLUE_BLINK,   /* 2 Hz: pairing window open */
} leds_blue_mode_t;

/** Set up both LEDs and start the LED task. Call once. */
esp_err_t leds_init(void);

void leds_blue_set(leds_blue_mode_t mode);

/** RGB LED off. */
void leds_rgb_off(void);

/** Fixed colour, 0-255 per channel, no brightness scaling (bring-up and debug). */
void leds_rgb_color(uint8_t r, uint8_t g, uint8_t b);

/** Moisture gradient: green at 100 %, yellow at 80 %, red at or below critical (see led_color.h). */
void leds_rgb_moisture(uint8_t percent, uint8_t critical);

/** No valid %: steady dim white (not calibrated, or the sensor reads out of range). */
void leds_rgb_no_reading(void);

/** Fault: red blinking at 1 Hz. */
void leds_rgb_fault(void);

#ifdef __cplusplus
}
#endif
