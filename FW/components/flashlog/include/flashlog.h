/*
 * The flash log (System ADR-012, FW ADR-010) on the `log` partition. Any task may
 * append: a mutex orders the writers. The ring buffer and the record are pure
 * (flashlog_ring.h, flashlog_record.h).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "flashlog_record.h"

/* The time stamp of a new record: Unix seconds with synced = true once the clock is
 * set, otherwise seconds since boot. */
typedef void (*flashlog_time_fn_t)(uint32_t *time, bool *synced);

/* Open the `log` partition and find where writing goes on (about 0.25 s with a full log).
 * If it cannot be opened (the partition missing, or the flash not read) this returns
 * the error and the log stays unavailable: the firmware carries on without it (FW task
 * 4.6, System ADR-012), appends return ESP_ERR_INVALID_STATE, reads return -1, and
 * Status carries the *log unavailable* flag. ESP_ERR_NO_MEM only for the mutex. */
esp_err_t flashlog_init(void);

/* false while the log could not be opened (the *log unavailable* flag). Any task. */
bool flashlog_available(void);

/* Only while the log is unavailable (ESP_ERR_INVALID_STATE otherwise, so the log can
 * never be wiped this way in normal use): erase the whole `log` partition, open it
 * again, and write a LOG_ERASED record. The old records and their numbers are lost:
 * the log starts again from record 1 (the Host treats it as a new log). The erase
 * holds the caller (70 ms with a nearly empty log, longer with a full one), so do not
 * call it from the BLE host task. */
esp_err_t flashlog_reinit(void);

/* Tests only (console `log fail`): make the log unavailable, as if opening had failed,
 * to try the carry-on path and flashlog_reinit(). */
void flashlog_test_fail(void);

/* Where the time stamps come from (FW task 4.3); until set, seconds since boot. */
void flashlog_set_time_source(flashlog_time_fn_t fn);

/* Append a record with the next sequence number and the time now. *seq may be NULL. */
esp_err_t flashlog_append(uint8_t type, uint8_t flags, uint32_t data, uint32_t *seq);

/* Read up to max records with seq >= from, oldest first. Returns how many (0 past the
 * newest), or -1 if the flash could not be read or the log is not open. */
int flashlog_read(uint32_t from, flashlog_rec_t *out, int max);

/* The oldest and newest sequence numbers held (0, 0 when empty), and the capacity. */
void flashlog_range(uint32_t *oldest, uint32_t *newest, uint32_t *capacity);

/* Tests only (console `log erase`): erase the log, then write a LOG_ERASED record so
 * the sequence numbers go on. */
esp_err_t flashlog_erase(void);
