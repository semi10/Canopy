/*
 * Minute moisture sampling for the RGB LED and Status (FW task 2.3, System ADR-010).
 *
 * One task reads the sensor at boot and then every SAMPLER_PERIOD_MS, turns the
 * reading into % with the current calibration and shows it on the RGB LED: the
 * gradient, or steady dim white when there is no valid % (not calibrated, or a
 * reading outside 100-3100 mV). No reading is taken while the pump runs: a due
 * one waits until SAMPLER_AFTER_PUMP_MS after it stops (the reading shifts up to
 * +19 mV while pumping, FW task 1.3).
 *
 * Phase 3 folds this into the app task; the hourly sample for the log and the
 * watering decision comes with it.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "moisture_cal.h"

#define SAMPLER_PERIOD_MS 60000u
#define SAMPLER_AFTER_PUMP_MS 2000u

typedef struct {
    bool taken;                   /* false until the first reading after boot */
    bool read_ok;                 /* false if the ADC read failed (then no valid %) */
    moisture_pct_status_t status; /* why there is no valid %, when there is none */
    uint8_t pct;                  /* valid only with read_ok and MOISTURE_PCT_OK */
    uint16_t mv;
    int64_t at_us;                /* uptime of the reading */
    int64_t next_us;              /* uptime the next reading is due */
} sampler_sample_t;

/* Start the sampling task. Call once, after the LEDs, moisture and settings are up. */
esp_err_t sampler_start(void);

/* Take a reading now (a setting or the calibration changed), then every period from it. */
void sampler_poke(void);

/* The latest reading. */
void sampler_last(sampler_sample_t *out);

/* true: the `led` debug commands own the RGB LED; false: the sampler shows the moisture again. */
void sampler_led_manual(bool manual);
