/*
 * The C6's clock (System ADR-012, FW ADR-010): Unix time, set by the Host (BLE,
 * Phase 5) or the console, and kept across every reset but a power cut.
 *
 * The system clock runs on the 40 MHz crystal while the C6 runs. Across a reset it
 * is kept by an anchor in RTC memory: the time paired with the RTC timer's count,
 * refreshed every minute and at every set. At boot the time is the anchor's plus the
 * RTC time since. The RTC timer runs on the internal RC oscillator, which is far less
 * accurate than the crystal, so it is trusted for at most about a minute plus the
 * reset itself. A power-on restarts the RTC timer and leaves RTC memory random: the
 * anchor's check fails and the clock is not set.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "clock_rule.h"
#include "esp_err.h"

/* Restore the clock from the anchor if it is valid, and start the minute refresh.
 * Call early in app_main. */
esp_err_t clock_init(void);

/* The clock now; false (and *unix_us untouched) while it is not set. Any task. */
bool clock_now_us(uint64_t *unix_us);
bool clock_now(uint32_t *unix_s);

/* Set the clock (any task, but the app task owns the time records). Returns which
 * rule applied; REFUSED leaves the clock as it was. */
clock_set_result_t clock_set(uint32_t unix_s);

/* The clock was restored from the anchor at boot (it is set unless set refused). */
bool clock_kept_at_boot(void);

/* Whole seconds since this boot: the time of an unsynced record. */
uint32_t clock_uptime_s(void);

/* The flash log's time source (flashlog_set_time_source). */
void clock_log_time(uint32_t *time, bool *synced);
