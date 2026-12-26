/*
 * Moisture calibration and the mV-to-% conversion (System ADR-006, ADR-010).
 * Pure logic, no ESP-IDF headers (FW ADR-005), so it is unit-tested on the PC.
 * The U101 reads higher when drier: dry is 0 %, wet is 100 %.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MOISTURE_CAL_UNSET 0          /* a calibration point that has not been set */
#define MOISTURE_CAL_SAMPLES 10       /* readings averaged into one point, 1 s apart */
#define MOISTURE_CAL_MAX_SPREAD_MV 20 /* highest minus lowest of those readings */
#define MOISTURE_CAL_MIN_SPAN_MV 100  /* dry must read at least this much above wet */
#define MOISTURE_VALID_MIN_MV 100     /* a reading outside this range means no valid % */
#define MOISTURE_VALID_MAX_MV 3100    /* (sensor unplugged or faulty) */

typedef enum {
    MOISTURE_CAL_OK,
    MOISTURE_CAL_SPREAD, /* readings spread more than MOISTURE_CAL_MAX_SPREAD_MV */
    MOISTURE_CAL_RANGE,  /* the average is outside the valid range */
    MOISTURE_CAL_EMPTY,  /* no readings */
} moisture_cal_result_t;

/*
 * One calibration point from n readings: their rounded mean goes to *point_mv
 * and their spread (highest minus lowest) to *spread_mv, both also on failure.
 */
moisture_cal_result_t moisture_cal_point(const uint16_t *mv, size_t n, uint16_t *point_mv,
                                         uint16_t *spread_mv);

/* True if both points are set and dry reads at least MOISTURE_CAL_MIN_SPAN_MV above wet. */
bool moisture_cal_pair_ok(uint16_t dry_mv, uint16_t wet_mv);

typedef enum {
    MOISTURE_PCT_OK,
    MOISTURE_PCT_NOT_CALIBRATED, /* a point is unset, or the pair is not valid */
    MOISTURE_PCT_OUT_OF_RANGE,   /* the reading is outside the valid range */
} moisture_pct_status_t;

/*
 * Percent from a reading: 0 at the dry point, 100 at the wet point, linear in
 * between, rounded, clamped to 0-100. *pct is written only on MOISTURE_PCT_OK.
 */
moisture_pct_status_t moisture_percent(uint16_t mv, uint16_t dry_mv, uint16_t wet_mv,
                                       uint8_t *pct);
