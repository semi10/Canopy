/*
 * Settings in NVS (FW task 2.1, FW ADR-008, System ADR-010): one key per
 * setting, checked against the rules in settings_rules.h. Thread-safe.
 *
 * This module also owns NVS start-up: if NVS cannot be used it is erased and
 * the C6 carries on with the defaults, and a *settings reset* flag is raised
 * (kept in NVS, so it survives a reboot until cleared). The flag is also raised
 * when a marker key is missing: NVS dropped corrupt pages by itself, or the C6 is new.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "settings_rules.h"

/* Start NVS (erasing it if unusable), then load and check every setting.
 * Call before anything else that uses NVS (BLE bonds). */
esp_err_t settings_init(void);

/* A copy of the current settings. */
void settings_get(settings_t *out);

/* One current value. */
uint16_t settings_value(setting_id_t id);

/*
 * Change one setting, in RAM and NVS. ESP_OK when stored; ESP_ERR_INVALID_ARG
 * when the rules refuse it, with the reason in msg (may be NULL); another
 * error if NVS fails, in which case nothing changes.
 */
esp_err_t settings_set(setting_id_t id, uint16_t value, char *msg, size_t msg_len);

/* The settings reset flag: raised when NVS had to be erased, until cleared. */
bool settings_reset_flag(void);
esp_err_t settings_clear_reset_flag(void);

typedef enum {
    SETTINGS_CAL_DRY,
    SETTINGS_CAL_WET,
} settings_cal_point_t;

/*
 * Take a calibration point from the sensor as it is now: MOISTURE_CAL_SAMPLES
 * readings 1 s apart (blocks about 10 s), then store it if every rule passes
 * (System ADR-010). ESP_ERR_INVALID_STATE if the pump runs, ESP_ERR_INVALID_ARG
 * if the readings or the pair are refused; msg (may be NULL) says what happened.
 */
esp_err_t settings_calibrate(settings_cal_point_t which, char *msg, size_t msg_len);
