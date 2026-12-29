/* Settings rules (see settings_rules.h). */
#include "settings_rules.h"

#include <stdio.h>
#include <string.h>

#include "moisture_cal.h"
#include "pump_limits.h"

static const setting_info_t INFO[SETTING_COUNT] = {
    [SETTING_AUTO_ON] = {"auto_on", "", 0, 1, 0, false},
    [SETTING_CRIT_PCT] = {"crit_pct", "%", 5, 95, 55, false},
    [SETTING_AMOUNT_ML] = {"amount_ml", "ml", 1, SETTINGS_AMOUNT_MAX_ML, SETTINGS_UNSET, true},
    [SETTING_FLOW_DML] = {"flow_dml", "0.1 ml/s", 10, 500, 100, false},
    [SETTING_SOAK_MIN] = {"soak_min", "min", 1, 120, 15, false},
    [SETTING_PER_DAY] = {"per_day", "", 1, 4, 1, false},
    [SETTING_CAL_DRY_MV] = {"cal_dry_mv", "mV", MOISTURE_VALID_MIN_MV, MOISTURE_VALID_MAX_MV,
                            SETTINGS_UNSET, true},
    [SETTING_CAL_WET_MV] = {"cal_wet_mv", "mV", MOISTURE_VALID_MIN_MV, MOISTURE_VALID_MAX_MV,
                            SETTINGS_UNSET, true},
};

const setting_info_t *setting_info(setting_id_t id)
{
    return id < SETTING_COUNT ? &INFO[id] : NULL;
}

setting_id_t setting_find(const char *key)
{
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (strcmp(INFO[i].key, key) == 0) {
            return (setting_id_t)i;
        }
    }
    return SETTING_COUNT;
}

void settings_defaults(settings_t *s)
{
    for (int i = 0; i < SETTING_COUNT; i++) {
        s->v[i] = INFO[i].def;
    }
}

static bool in_range(setting_id_t id, uint16_t value)
{
    const setting_info_t *in = &INFO[id];
    return (value >= in->min && value <= in->max) ||
           (in->may_be_unset && value == SETTINGS_UNSET);
}

uint32_t settings_run_ms(uint16_t amount_ml, uint16_t flow_dml)
{
    if (amount_ml == 0 || flow_dml == 0) {
        return 0;
    }
    /* ml ÷ (dml / 10) s = ml × 10 000 / dml ms */
    return ((uint32_t)amount_ml * 10000u + flow_dml / 2u) / flow_dml;
}

uint16_t settings_max_amount_ml(uint16_t flow_dml)
{
    uint32_t ml = (uint32_t)flow_dml * PUMP_MAX_MS / 10000u; /* rounded down: always fits */
    return (uint16_t)(ml < SETTINGS_AMOUNT_MAX_ML ? ml : SETTINGS_AMOUNT_MAX_ML);
}

static bool too_long(const settings_t *s)
{
    return settings_run_ms(s->v[SETTING_AMOUNT_ML], s->v[SETTING_FLOW_DML]) > PUMP_MAX_MS;
}

static bool cal_out_of_order(const settings_t *s)
{
    uint16_t dry = s->v[SETTING_CAL_DRY_MV], wet = s->v[SETTING_CAL_WET_MV];
    return dry != SETTINGS_UNSET && wet != SETTINGS_UNSET && !moisture_cal_pair_ok(dry, wet);
}

settings_err_t settings_check(const settings_t *s, setting_id_t *bad)
{
    setting_id_t dummy;
    bad = bad ? bad : &dummy;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (!in_range((setting_id_t)i, s->v[i])) {
            *bad = (setting_id_t)i;
            return SETTINGS_ERR_RANGE;
        }
    }
    if (too_long(s)) {
        *bad = SETTING_AMOUNT_ML;
        return SETTINGS_ERR_TOO_LONG;
    }
    if (cal_out_of_order(s)) {
        *bad = SETTING_CAL_DRY_MV;
        return SETTINGS_ERR_CAL_ORDER;
    }
    *bad = SETTING_COUNT;
    return SETTINGS_OK;
}

settings_err_t settings_try_set(settings_t *s, setting_id_t id, uint16_t value, setting_id_t *bad)
{
    if (id >= SETTING_COUNT) {
        if (bad) {
            *bad = SETTING_COUNT;
        }
        return SETTINGS_ERR_RANGE;
    }
    settings_t next = *s;
    next.v[id] = value;
    if (!in_range(id, value)) { /* name the setting being set, not the first bad one */
        if (bad) {
            *bad = id;
        }
        return SETTINGS_ERR_RANGE;
    }
    settings_err_t err = settings_check(&next, bad);
    if (err == SETTINGS_OK) {
        *s = next;
    }
    return err;
}

settings_err_t settings_check_change(const settings_t *cur, const settings_t *want, uint32_t mask,
                                     settings_t *next, setting_id_t *bad)
{
    *next = *cur;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (mask & (1u << i)) {
            next->v[i] = want->v[i];
        }
    }
    return settings_check(next, bad);
}

int settings_change_order(const settings_t *cur, const settings_t *next,
                          setting_id_t order[SETTING_COUNT])
{
    /* A smaller amount fits the old flow rate, and the old amount fits a flow rate that
     * allows a larger one. */
    bool amount_first = next->v[SETTING_AMOUNT_ML] <= cur->v[SETTING_AMOUNT_ML];
    bool on = next->v[SETTING_AUTO_ON] != 0;
    const setting_id_t all[] = {
        on ? SETTING_CRIT_PCT : SETTING_AUTO_ON,
        on ? SETTING_SOAK_MIN : SETTING_CRIT_PCT,
        on ? SETTING_PER_DAY : SETTING_SOAK_MIN,
        amount_first ? SETTING_AMOUNT_ML : SETTING_FLOW_DML,
        amount_first ? SETTING_FLOW_DML : SETTING_AMOUNT_ML,
        on ? SETTING_AUTO_ON : SETTING_PER_DAY,
    };
    int n = 0;
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        if (cur->v[all[i]] != next->v[all[i]]) {
            order[n++] = all[i];
        }
    }
    return n;
}

uint16_t settings_limit(const settings_t *refused, settings_err_t err, setting_id_t bad)
{
    const setting_info_t *in = setting_info(bad);
    switch (err) {
    case SETTINGS_ERR_RANGE:
        return !in ? 0 : refused->v[bad] < in->min ? in->min : in->max;
    case SETTINGS_ERR_TOO_LONG:
        return settings_max_amount_ml(refused->v[SETTING_FLOW_DML]);
    case SETTINGS_ERR_CAL_ORDER:
        return MOISTURE_CAL_MIN_SPAN_MV;
    default:
        return 0;
    }
}

uint32_t settings_sanitize(settings_t *s)
{
    uint32_t reset = 0;
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (!in_range((setting_id_t)i, s->v[i])) {
            s->v[i] = INFO[i].def;
            reset |= 1u << i;
        }
    }
    if (too_long(s)) {
        s->v[SETTING_AMOUNT_ML] = SETTINGS_UNSET;
        reset |= 1u << SETTING_AMOUNT_ML;
    }
    if (cal_out_of_order(s)) {
        s->v[SETTING_CAL_DRY_MV] = SETTINGS_UNSET;
        s->v[SETTING_CAL_WET_MV] = SETTINGS_UNSET;
        reset |= (1u << SETTING_CAL_DRY_MV) | (1u << SETTING_CAL_WET_MV);
    }
    return reset;
}

void settings_explain(const settings_t *s, settings_err_t err, setting_id_t bad, char *buf,
                      size_t len)
{
    const setting_info_t *in = setting_info(bad);
    switch (err) {
    case SETTINGS_OK:
        snprintf(buf, len, "OK");
        break;
    case SETTINGS_ERR_RANGE:
        if (!in) {
            snprintf(buf, len, "Unknown setting");
        } else {
            snprintf(buf, len, "%s must be %u-%u%s%s%s", in->key, in->min, in->max,
                     in->unit[0] ? " " : "", in->unit, in->may_be_unset ? ", or 0 to unset" : "");
        }
        break;
    case SETTINGS_ERR_TOO_LONG: {
        uint16_t ml = s->v[SETTING_AMOUNT_ML], dml = s->v[SETTING_FLOW_DML];
        uint32_t ms = settings_run_ms(ml, dml);
        snprintf(buf, len, "%u ml needs %lu.%lu s at %u.%u ml/s; the limit is %lu s (at most %u ml)",
                 ml, (unsigned long)(ms / 1000), (unsigned long)(ms % 1000 / 100), dml / 10,
                 dml % 10, (unsigned long)(PUMP_MAX_MS / 1000), settings_max_amount_ml(dml));
        break;
    }
    case SETTINGS_ERR_CAL_ORDER:
        snprintf(buf, len, "dry (%u mV) must read at least %u mV above wet (%u mV)",
                 s->v[SETTING_CAL_DRY_MV], MOISTURE_CAL_MIN_SPAN_MV, s->v[SETTING_CAL_WET_MV]);
        break;
    }
}
