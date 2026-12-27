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

/* How a run ended. */
typedef enum {
    PUMP_END_TIME_UP, /* its timer stopped it */
    PUMP_END_STOPPED, /* pump_stop() */
    PUMP_END_GUARD,   /* the guard's backstop, at least 1 s late (FW ADR-007) */
} pump_end_t;

/* Called once at the end of every run, from the task that stopped it (the esp_timer
 * task, the guard task or pump_stop()'s caller), after the pump is off. Keep it short
 * and never block: post the event and return (FW ADR-009). */
typedef void (*pump_on_stop_t)(pump_end_t end);

/* Register the one on-stop callback (NULL removes it). */
void pump_set_on_stop(pump_on_stop_t cb);

/* Debug only (task 3.6, console `pump guard`): cancel the running run's stop timer,
 * so the guard has to stop it. */
void pump_debug_drop_timer(void);
