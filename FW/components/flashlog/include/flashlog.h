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

/* Open the `log` partition and find where writing goes on (about 0.25 s with a full log). */
esp_err_t flashlog_init(void);

/* Where the time stamps come from (FW task 4.3); until set, seconds since boot. */
void flashlog_set_time_source(flashlog_time_fn_t fn);

/* Append a record with the next sequence number and the time now. *seq may be NULL. */
esp_err_t flashlog_append(uint8_t type, uint8_t flags, uint32_t data, uint32_t *seq);

/* Read up to max records with seq >= from, oldest first. Returns how many (0 on error). */
int flashlog_read(uint32_t from, flashlog_rec_t *out, int max);

/* The oldest and newest sequence numbers held (0, 0 when empty), and the capacity. */
void flashlog_range(uint32_t *oldest, uint32_t *newest, uint32_t *capacity);

/* Tests only (console `log erase`): erase the log, then write a LOG_ERASED record so
 * the sequence numbers go on. */
esp_err_t flashlog_erase(void);
