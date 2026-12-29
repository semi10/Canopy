/*
 * Settings: ranges, defaults, the checks that refuse a bad change, and the
 * ml-to-run-time conversion (System ADR-007, ADR-010; FW ADR-008).
 * Pure logic, no ESP-IDF headers (FW ADR-005), so it is unit-tested on the PC.
 * Every setting is a uint16_t, stored under its own NVS key.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SETTINGS_UNSET 0 /* watering amount and calibration points: not set */

/* Largest watering amount a run may give (System ADR-007). */
#define SETTINGS_AMOUNT_MAX_ML 500

typedef enum {
    SETTING_AUTO_ON,    /* automatic watering: 0 off, 1 on */
    SETTING_CRIT_PCT,   /* critical level, % */
    SETTING_AMOUNT_ML,  /* watering amount, ml (SETTINGS_UNSET: not set) */
    SETTING_FLOW_DML,   /* flow rate, 0.1 ml/s */
    SETTING_SOAK_MIN,   /* soak delay, minutes */
    SETTING_PER_DAY,    /* waterings per day */
    SETTING_CAL_DRY_MV, /* calibration dry point, mV (SETTINGS_UNSET: not set) */
    SETTING_CAL_WET_MV, /* calibration wet point, mV (SETTINGS_UNSET: not set) */
    SETTING_COUNT
} setting_id_t;

typedef struct {
    const char *key;  /* NVS key and console name (at most 15 characters) */
    const char *unit; /* for display */
    uint16_t min, max, def;
    bool may_be_unset; /* SETTINGS_UNSET is allowed besides min..max */
} setting_info_t;

typedef struct {
    uint16_t v[SETTING_COUNT];
} settings_t;

typedef enum {
    SETTINGS_OK,
    SETTINGS_ERR_RANGE,     /* a value outside its range */
    SETTINGS_ERR_TOO_LONG,  /* amount ÷ flow rate is longer than PUMP_MAX_MS */
    SETTINGS_ERR_CAL_ORDER, /* dry does not read MOISTURE_CAL_MIN_SPAN_MV above wet */
} settings_err_t;

const setting_info_t *setting_info(setting_id_t id);

/* The id whose key is `key`, or SETTING_COUNT if there is none. */
setting_id_t setting_find(const char *key);

void settings_defaults(settings_t *s);

/* Every value in range, then the rules between them. *bad (may be NULL) names the
 * offending setting: the amount for SETTINGS_ERR_TOO_LONG, dry for CAL_ORDER. */
settings_err_t settings_check(const settings_t *s, setting_id_t *bad);

/* Set one value if the result passes settings_check; otherwise leave *s unchanged. */
settings_err_t settings_try_set(settings_t *s, setting_id_t id, uint16_t value, setting_id_t *bad);

/*
 * A change of several settings (System ADR-013): the ones in mask (1 << id) take their
 * value from `want`, and the result is checked as a whole. *next is the result, also
 * when refused (for settings_limit). *bad as in settings_check.
 */
settings_err_t settings_check_change(const settings_t *cur, const settings_t *want, uint32_t mask,
                                     settings_t *next, setting_id_t *bad);

/* The settings that differ between cur and next, in an order in which every step on the
 * way passes the rules (both pass them). Automatic watering is switched off first and on
 * last. Returns how many. The calibration points are not included: they are set one at
 * a time. */
int settings_change_order(const settings_t *cur, const settings_t *next,
                          setting_id_t order[SETTING_COUNT]);

/* The limit a refused change broke: the nearest allowed value, the largest amount at the
 * flow rate (ml), or the smallest distance between the points (mV). */
uint16_t settings_limit(const settings_t *refused, settings_err_t err, setting_id_t bad);

/*
 * For values loaded from NVS: anything out of range goes back to its default;
 * an amount the time limit can't deliver, or a calibration pair in the wrong
 * order, goes back to unset. Returns a bit mask (1 << id) of what was reset.
 */
uint32_t settings_sanitize(settings_t *s);

/* Run time in ms for an amount at a flow rate, rounded; 0 if either is 0. */
uint32_t settings_run_ms(uint16_t amount_ml, uint16_t flow_dml);

/* The largest amount allowed at a flow rate: 500 ml, or less if 75 s can't deliver it. */
uint16_t settings_max_amount_ml(uint16_t flow_dml);

/* One line saying why a change was refused, for the console (and the log). `s` holds the
 * refused values: for settings_try_set, the current settings with the new value applied. */
void settings_explain(const settings_t *s, settings_err_t err, setting_id_t bad, char *buf,
                      size_t len);
