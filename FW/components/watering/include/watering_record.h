/*
 * The flash log record for each log entry of the watering logic (System ADR-012,
 * FW ADR-010). Pure, tested on the PC. The app task writes the records in apply().
 */
#pragma once

#include <stdint.h>

#include "flashlog_record.h"
#include "watering.h"

typedef struct {
    uint8_t type;  /* FLASHLOG_* */
    uint8_t flags; /* the sample status; the log adds the unsynced flag */
    uint32_t data;
} watering_record_t;

/* sample: the reading of the hourly or check sample the entry is about
 * (flashlog_sample_data); ignored for the other entries. */
watering_record_t watering_log_record(const watering_log_t *e, uint32_t sample);

flashlog_by_t watering_by_record(watering_by_t by);
