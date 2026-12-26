/*
 * Watering Unit pump: PUMP_EN on GPIO2, active high (FW tasks 1.2, 1.4).
 * Safety layers are listed in FW ADR-007: every run has a hard time limit
 * enforced here, whoever asks for it.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "pump_limits.h"

/* Call first in app_main: drives GPIO2 low before anything else runs. */
esp_err_t pump_init(void);

/* Run the pump for 1..PUMP_MAX_MS milliseconds; it stops by itself.
 * ESP_ERR_INVALID_ARG outside that range, ESP_ERR_INVALID_STATE if already running. */
esp_err_t pump_run_ms(uint32_t ms);

/* Stop now. Safe to call at any time, also when the pump is off. */
void pump_stop(void);

/* True while running; *elapsed_ms and *planned_ms (either may be NULL) describe the run. */
bool pump_running(uint32_t *elapsed_ms, uint32_t *planned_ms);
