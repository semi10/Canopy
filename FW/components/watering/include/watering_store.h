/*
 * The watering state in NVS (System ADR-011, FW ADR-009): namespace "watering",
 * one key per item (fault, warning, check_due, run0-run3), as for the settings
 * (FW ADR-008). Used by the app task only. NVS must be started first (settings_init).
 */
#pragma once

#include "esp_err.h"
#include "watering.h"

/* Open the namespace and read the state; a missing key reads as 0 (nothing saved). */
esp_err_t watering_store_load(watering_saved_t *out);

/* Write the keys that differ from what was last loaded or saved, then commit. */
esp_err_t watering_store_save(const watering_saved_t *s);
