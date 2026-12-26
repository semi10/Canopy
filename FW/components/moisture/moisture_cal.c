/* Moisture calibration and the mV-to-% conversion (see moisture_cal.h). */
#include "moisture_cal.h"

static bool in_valid_range(uint32_t mv)
{
    return mv >= MOISTURE_VALID_MIN_MV && mv <= MOISTURE_VALID_MAX_MV;
}

moisture_cal_result_t moisture_cal_point(const uint16_t *mv, size_t n, uint16_t *point_mv,
                                         uint16_t *spread_mv)
{
    *point_mv = MOISTURE_CAL_UNSET;
    *spread_mv = 0;
    if (n == 0) {
        return MOISTURE_CAL_EMPTY;
    }
    uint32_t sum = 0;
    uint16_t lo = mv[0], hi = mv[0];
    for (size_t i = 0; i < n; i++) {
        sum += mv[i];
        if (mv[i] < lo) {
            lo = mv[i];
        }
        if (mv[i] > hi) {
            hi = mv[i];
        }
    }
    *point_mv = (uint16_t)((sum + n / 2) / n);
    *spread_mv = (uint16_t)(hi - lo);
    if (*spread_mv > MOISTURE_CAL_MAX_SPREAD_MV) {
        return MOISTURE_CAL_SPREAD;
    }
    if (!in_valid_range(*point_mv)) {
        return MOISTURE_CAL_RANGE;
    }
    return MOISTURE_CAL_OK;
}

bool moisture_cal_pair_ok(uint16_t dry_mv, uint16_t wet_mv)
{
    return dry_mv != MOISTURE_CAL_UNSET && wet_mv != MOISTURE_CAL_UNSET &&
           (uint32_t)dry_mv >= (uint32_t)wet_mv + MOISTURE_CAL_MIN_SPAN_MV;
}

moisture_pct_status_t moisture_percent(uint16_t mv, uint16_t dry_mv, uint16_t wet_mv,
                                       uint8_t *pct)
{
    if (!moisture_cal_pair_ok(dry_mv, wet_mv)) {
        return MOISTURE_PCT_NOT_CALIBRATED;
    }
    if (!in_valid_range(mv)) {
        return MOISTURE_PCT_OUT_OF_RANGE;
    }
    uint32_t span = (uint32_t)dry_mv - wet_mv;
    uint32_t below_dry = mv >= dry_mv ? 0 : (uint32_t)dry_mv - mv; /* drier than dry: 0 % */
    if (below_dry > span) {
        below_dry = span; /* wetter than wet: 100 % */
    }
    *pct = (uint8_t)((below_dry * 100 + span / 2) / span);
    return MOISTURE_PCT_OK;
}
