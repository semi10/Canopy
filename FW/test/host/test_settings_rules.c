/* PC tests for the settings rules (components/settings/settings_rules.c, System ADR-007, ADR-010). */
#include <string.h>

#include "pump_limits.h"
#include "settings_rules.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static settings_t s;

static void defaults(void)
{
    settings_defaults(&s);
}

static void test_defaults_match_adr_010(void)
{
    defaults();
    TEST_ASSERT_EQUAL_UINT16(0, s.v[SETTING_AUTO_ON]);
    TEST_ASSERT_EQUAL_UINT16(55, s.v[SETTING_CRIT_PCT]);
    TEST_ASSERT_EQUAL_UINT16(SETTINGS_UNSET, s.v[SETTING_AMOUNT_ML]);
    TEST_ASSERT_EQUAL_UINT16(100, s.v[SETTING_FLOW_DML]);
    TEST_ASSERT_EQUAL_UINT16(15, s.v[SETTING_SOAK_MIN]);
    TEST_ASSERT_EQUAL_UINT16(1, s.v[SETTING_PER_DAY]);
    TEST_ASSERT_EQUAL_UINT16(SETTINGS_UNSET, s.v[SETTING_CAL_DRY_MV]);
    TEST_ASSERT_EQUAL_UINT16(SETTINGS_UNSET, s.v[SETTING_CAL_WET_MV]);
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_check(&s, NULL));
}

static void test_keys_fit_nvs_and_are_found(void)
{
    for (int i = 0; i < SETTING_COUNT; i++) {
        const setting_info_t *in = setting_info((setting_id_t)i);
        TEST_ASSERT_NOT_NULL(in);
        TEST_ASSERT_TRUE(strlen(in->key) <= 15); /* NVS_KEY_NAME_MAX_SIZE - 1 */
        TEST_ASSERT_EQUAL(i, setting_find(in->key));
    }
    TEST_ASSERT_EQUAL(SETTING_COUNT, setting_find("nope"));
    TEST_ASSERT_NULL(setting_info(SETTING_COUNT));
}

static void test_range_edges(void)
{
    setting_id_t bad;
    defaults();
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_CRIT_PCT, 5, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_CRIT_PCT, 95, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_CRIT_PCT, 4, &bad));
    TEST_ASSERT_EQUAL(SETTING_CRIT_PCT, bad);
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_CRIT_PCT, 96, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_SOAK_MIN, 0, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_SOAK_MIN, 121, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_PER_DAY, 5, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_FLOW_DML, 9, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_FLOW_DML, 501, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_AUTO_ON, 2, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_AMOUNT_ML, 501, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_CAL_DRY_MV, 99, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_CAL_WET_MV, 3101, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_COUNT, 1, &bad));
    TEST_ASSERT_EQUAL_UINT16(95, s.v[SETTING_CRIT_PCT]); /* refusals changed nothing */
}

static void test_unset_only_where_allowed(void)
{
    setting_id_t bad;
    defaults();
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_AMOUNT_ML, 200, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_AMOUNT_ML, SETTINGS_UNSET, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_CAL_DRY_MV, SETTINGS_UNSET, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_RANGE, settings_try_set(&s, SETTING_CRIT_PCT, 0, &bad));
}

static void test_run_time_from_ml(void)
{
    TEST_ASSERT_EQUAL_UINT32(50000, settings_run_ms(500, 100)); /* 500 ml at 10 ml/s */
    TEST_ASSERT_EQUAL_UINT32(15500, settings_run_ms(155, 100)); /* no 10 ml steps */
    TEST_ASSERT_EQUAL_UINT32(10309, settings_run_ms(100, 97));  /* 10309.3 rounds down */
    TEST_ASSERT_EQUAL_UINT32(20, settings_run_ms(1, 500));
    TEST_ASSERT_EQUAL_UINT32(0, settings_run_ms(0, 100));
    TEST_ASSERT_EQUAL_UINT32(0, settings_run_ms(100, 0));
}

static void test_amount_limited_by_500_ml_and_75_s(void)
{
    setting_id_t bad;
    defaults(); /* 10 ml/s */
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_AMOUNT_ML, 500, &bad));
    /* at 6.7 ml/s, 500 ml needs 74.6 s: allowed; at 6.6 ml/s, 75.8 s: refused */
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_FLOW_DML, 67, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_TOO_LONG, settings_try_set(&s, SETTING_FLOW_DML, 66, &bad));
    TEST_ASSERT_EQUAL(SETTING_AMOUNT_ML, bad);
    TEST_ASSERT_EQUAL_UINT16(67, s.v[SETTING_FLOW_DML]); /* unchanged */

    /* the same rule, the other way round: a slow pump, then a big amount */
    defaults();
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_FLOW_DML, 50, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_AMOUNT_ML, 375, &bad)); /* 75 s */
    TEST_ASSERT_EQUAL(SETTINGS_ERR_TOO_LONG, settings_try_set(&s, SETTING_AMOUNT_ML, 376, &bad));
}

static void test_max_amount(void)
{
    TEST_ASSERT_EQUAL_UINT16(500, settings_max_amount_ml(100));
    TEST_ASSERT_EQUAL_UINT16(500, settings_max_amount_ml(500));
    TEST_ASSERT_EQUAL_UINT16(375, settings_max_amount_ml(50));
    TEST_ASSERT_EQUAL_UINT16(75, settings_max_amount_ml(10));
    /* whatever the flow rate, the largest amount always fits the pump's limit */
    for (uint16_t dml = 10; dml <= 500; dml++) {
        TEST_ASSERT_TRUE(settings_run_ms(settings_max_amount_ml(dml), dml) <= PUMP_MAX_MS);
    }
}

static void test_calibration_order(void)
{
    setting_id_t bad;
    defaults();
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_CAL_WET_MV, 1336, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_ERR_CAL_ORDER, settings_try_set(&s, SETTING_CAL_DRY_MV, 1435, &bad));
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_try_set(&s, SETTING_CAL_DRY_MV, 1436, &bad));
    /* a wet point too close to the stored dry one is refused as well */
    TEST_ASSERT_EQUAL(SETTINGS_ERR_CAL_ORDER, settings_try_set(&s, SETTING_CAL_WET_MV, 1400, &bad));
    TEST_ASSERT_EQUAL_UINT16(1336, s.v[SETTING_CAL_WET_MV]);
}

static void test_sanitize_loaded_values(void)
{
    defaults();
    s.v[SETTING_CRIT_PCT] = 0;      /* out of range: back to 55 */
    s.v[SETTING_FLOW_DML] = 50;     /* in range */
    s.v[SETTING_AMOUNT_ML] = 500;   /* in range, but 100 s at 5 ml/s: unset */
    s.v[SETTING_CAL_DRY_MV] = 1336; /* swapped pair: both unset */
    s.v[SETTING_CAL_WET_MV] = 1776;
    uint32_t reset = settings_sanitize(&s);
    TEST_ASSERT_EQUAL_HEX32((1u << SETTING_CRIT_PCT) | (1u << SETTING_AMOUNT_ML) |
                                (1u << SETTING_CAL_DRY_MV) | (1u << SETTING_CAL_WET_MV),
                            reset);
    TEST_ASSERT_EQUAL_UINT16(55, s.v[SETTING_CRIT_PCT]);
    TEST_ASSERT_EQUAL_UINT16(50, s.v[SETTING_FLOW_DML]);
    TEST_ASSERT_EQUAL_UINT16(SETTINGS_UNSET, s.v[SETTING_AMOUNT_ML]);
    TEST_ASSERT_EQUAL_UINT16(SETTINGS_UNSET, s.v[SETTING_CAL_DRY_MV]);
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_check(&s, NULL));

    defaults();
    TEST_ASSERT_EQUAL_HEX32(0, settings_sanitize(&s)); /* nothing to fix */
}

/* From cur to next, one key at a time: every step must pass the rules. */
static int steps(const settings_t *cur, const settings_t *next, setting_id_t *order)
{
    int n = settings_change_order(cur, next, order);
    settings_t at = *cur;
    for (int i = 0; i < n; i++) {
        at.v[order[i]] = next->v[order[i]];
        TEST_ASSERT_EQUAL(SETTINGS_OK, settings_check(&at, NULL));
    }
    TEST_ASSERT_EQUAL_UINT16_ARRAY(next->v, at.v, SETTING_COUNT);
    return n;
}

static void test_change_is_checked_as_a_whole(void)
{
    defaults();
    settings_t want = {0}, next;
    setting_id_t bad;
    const uint32_t both = 1u << SETTING_AMOUNT_ML | 1u << SETTING_FLOW_DML;
    s.v[SETTING_AMOUNT_ML] = 100;
    s.v[SETTING_FLOW_DML] = 20;
    want.v[SETTING_AMOUNT_ML] = 500; /* only fits together with the new flow rate */
    want.v[SETTING_FLOW_DML] = 100;
    TEST_ASSERT_EQUAL(SETTINGS_ERR_TOO_LONG,
                      settings_check_change(&s, &want, 1u << SETTING_AMOUNT_ML, &next, &bad));
    TEST_ASSERT_EQUAL(SETTING_AMOUNT_ML, bad);
    TEST_ASSERT_EQUAL(150, settings_limit(&next, SETTINGS_ERR_TOO_LONG, bad));
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_check_change(&s, &want, both, &next, &bad));
    TEST_ASSERT_EQUAL(55, next.v[SETTING_CRIT_PCT]); /* not in the mask: kept */
    setting_id_t order[SETTING_COUNT];
    TEST_ASSERT_EQUAL(2, steps(&s, &next, order));
    TEST_ASSERT_EQUAL(2, steps(&next, &s, order)); /* and back */
    TEST_ASSERT_EQUAL(0, steps(&s, &s, order));
}

static void test_every_amount_and_flow_change_has_safe_steps(void)
{
    static const uint16_t ml[] = {0, 1, 75, 76, 375, 500}, dml[] = {10, 11, 50, 67, 100, 500};
    setting_id_t order[SETTING_COUNT];
    for (int i = 0; i < 36 * 36; i++) {
        settings_t a, b;
        settings_defaults(&a);
        b = a;
        a.v[SETTING_AMOUNT_ML] = ml[i % 6];
        a.v[SETTING_FLOW_DML] = dml[i / 6 % 6];
        b.v[SETTING_AMOUNT_ML] = ml[i / 36 % 6];
        b.v[SETTING_FLOW_DML] = dml[i / 216];
        if (settings_check(&a, NULL) == SETTINGS_OK && settings_check(&b, NULL) == SETTINGS_OK) {
            steps(&a, &b, order);
        }
    }
}

static void test_automatic_watering_goes_off_first_and_on_last(void)
{
    defaults();
    settings_t next = {.v = {1, 40, 200, 90, 20, 2, 0, 0}};
    setting_id_t order[SETTING_COUNT];
    TEST_ASSERT_EQUAL(6, steps(&s, &next, order));
    TEST_ASSERT_EQUAL(SETTING_AUTO_ON, order[5]);
    TEST_ASSERT_EQUAL(6, steps(&next, &s, order));
    TEST_ASSERT_EQUAL(SETTING_AUTO_ON, order[0]);
}

static void test_limits(void)
{
    defaults();
    s.v[SETTING_CRIT_PCT] = 3;
    TEST_ASSERT_EQUAL(5, settings_limit(&s, SETTINGS_ERR_RANGE, SETTING_CRIT_PCT));
    s.v[SETTING_CRIT_PCT] = 96;
    TEST_ASSERT_EQUAL(95, settings_limit(&s, SETTINGS_ERR_RANGE, SETTING_CRIT_PCT));
    TEST_ASSERT_EQUAL(100, settings_limit(&s, SETTINGS_ERR_CAL_ORDER, SETTING_CAL_DRY_MV));
}

static void test_explanations(void)
{
    char buf[120];
    defaults();
    s.v[SETTING_FLOW_DML] = 50;
    s.v[SETTING_AMOUNT_ML] = 500;
    settings_explain(&s, SETTINGS_ERR_TOO_LONG, SETTING_AMOUNT_ML, buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("500 ml needs 100.0 s at 5.0 ml/s; the limit is 75 s (at most 375 ml)",
                             buf);
    settings_explain(&s, SETTINGS_ERR_RANGE, SETTING_CRIT_PCT, buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("crit_pct must be 5-95 %", buf);
    settings_explain(&s, SETTINGS_ERR_RANGE, SETTING_AUTO_ON, buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("auto_on must be 0-1", buf); /* no unit, no trailing space */
    settings_explain(&s, SETTINGS_ERR_RANGE, SETTING_AMOUNT_ML, buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("amount_ml must be 1-500 ml, or 0 to unset", buf);
    s.v[SETTING_CAL_DRY_MV] = 1400;
    s.v[SETTING_CAL_WET_MV] = 1336;
    settings_explain(&s, SETTINGS_ERR_CAL_ORDER, SETTING_CAL_DRY_MV, buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("dry (1400 mV) must read at least 100 mV above wet (1336 mV)", buf);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_defaults_match_adr_010);
    RUN_TEST(test_keys_fit_nvs_and_are_found);
    RUN_TEST(test_range_edges);
    RUN_TEST(test_unset_only_where_allowed);
    RUN_TEST(test_run_time_from_ml);
    RUN_TEST(test_amount_limited_by_500_ml_and_75_s);
    RUN_TEST(test_max_amount);
    RUN_TEST(test_calibration_order);
    RUN_TEST(test_sanitize_loaded_values);
    RUN_TEST(test_change_is_checked_as_a_whole);
    RUN_TEST(test_every_amount_and_flow_change_has_safe_steps);
    RUN_TEST(test_automatic_watering_goes_off_first_and_on_last);
    RUN_TEST(test_limits);
    RUN_TEST(test_explanations);
    return UNITY_END();
}
