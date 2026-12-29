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
 * Call before anything else that uses NVS (BLE bonds), and after flashlog_init:
 * a reset and a setting put back to its default at load are logged. */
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
/* A stored value that differs from the old one writes a log record: a setting, or a
 * calibration point (0 = cleared). */

/*
 * Change several settings together (System ADR-013): those in mask (1 << id, not the
 * calibration points) take their value from *want. All are changed or none. When the
 * rules refuse it: ESP_ERR_INVALID_ARG, with the rule, the setting and the limit (see
 * settings_rules.h). Another error: the flash.
 */
esp_err_t settings_change(const settings_t *want, uint32_t mask, settings_err_t *rule,
                          setting_id_t *bad, uint16_t *limit);

/* The settings reset flag: raised when NVS had to be erased, until cleared. */
bool settings_reset_flag(void);

/* Whether this boot found the settings lost: NVS erased, or the marker missing (a new C6). */
bool settings_lost_at_boot(void);
esp_err_t settings_clear_reset_flag(void);

/* Calibration points are taken by the app task's calibration job (FW ADR-009) and
 * stored with settings_set(SETTING_CAL_DRY_MV / SETTING_CAL_WET_MV, ...). */
