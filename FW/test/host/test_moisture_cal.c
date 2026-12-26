/* PC tests for calibration and mV-to-% (components/moisture/moisture_cal.c, System ADR-010). */
#include "moisture_cal.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* Task 1.1 measurements: dry air about 1776 mV, water about 1336 mV. */
#define DRY 1776
#define WET 1336

static void test_point_is_the_rounded_mean(void)
{
    uint16_t mv[10] = {1770, 1771, 1772, 1773, 1774, 1775, 1776, 1777, 1778, 1779};
    uint16_t point, spread;
    TEST_ASSERT_EQUAL(MOISTURE_CAL_OK, moisture_cal_point(mv, 10, &point, &spread));
    TEST_ASSERT_EQUAL_UINT16(1775, point); /* 17745 / 10 = 1774.5 rounds up */
    TEST_ASSERT_EQUAL_UINT16(9, spread);
}

static void test_point_refused_when_spread_too_wide(void)
{
    uint16_t ok[3] = {1760, 1770, 1780}; /* spread exactly 20: allowed */
    uint16_t wide[3] = {1760, 1770, 1781};
    uint16_t point, spread;
    TEST_ASSERT_EQUAL(MOISTURE_CAL_OK, moisture_cal_point(ok, 3, &point, &spread));
    TEST_ASSERT_EQUAL(MOISTURE_CAL_SPREAD, moisture_cal_point(wide, 3, &point, &spread));
    TEST_ASSERT_EQUAL_UINT16(21, spread); /* reported for the console message */
}

static void test_point_refused_outside_valid_range(void)
{
    uint16_t low[2] = {99, 99}, high[2] = {3101, 3101}, edge[2] = {100, 100};
    uint16_t point, spread;
    TEST_ASSERT_EQUAL(MOISTURE_CAL_RANGE, moisture_cal_point(low, 2, &point, &spread));
    TEST_ASSERT_EQUAL(MOISTURE_CAL_RANGE, moisture_cal_point(high, 2, &point, &spread));
    TEST_ASSERT_EQUAL(MOISTURE_CAL_OK, moisture_cal_point(edge, 2, &point, &spread));
}

static void test_point_from_nothing(void)
{
    uint16_t point = 1, spread = 1;
    TEST_ASSERT_EQUAL(MOISTURE_CAL_EMPTY, moisture_cal_point(NULL, 0, &point, &spread));
    TEST_ASSERT_EQUAL_UINT16(MOISTURE_CAL_UNSET, point);
}

static void test_pair_needs_both_points_and_100_mv(void)
{
    TEST_ASSERT_TRUE(moisture_cal_pair_ok(DRY, WET));
    TEST_ASSERT_TRUE(moisture_cal_pair_ok(1500, 1400));  /* exactly 100 mV */
    TEST_ASSERT_FALSE(moisture_cal_pair_ok(1499, 1400)); /* 99 mV */
    TEST_ASSERT_FALSE(moisture_cal_pair_ok(WET, DRY));   /* swapped */
    TEST_ASSERT_FALSE(moisture_cal_pair_ok(DRY, MOISTURE_CAL_UNSET));
    TEST_ASSERT_FALSE(moisture_cal_pair_ok(MOISTURE_CAL_UNSET, WET));
}

static void test_percent_at_the_points_and_between(void)
{
    uint8_t pct = 255;
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OK, moisture_percent(DRY, DRY, WET, &pct));
    TEST_ASSERT_EQUAL_UINT8(0, pct);
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OK, moisture_percent(WET, DRY, WET, &pct));
    TEST_ASSERT_EQUAL_UINT8(100, pct);
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OK, moisture_percent(1556, DRY, WET, &pct));
    TEST_ASSERT_EQUAL_UINT8(50, pct); /* halfway: 220 of 440 mV */
    /* damp soil from task 1.1: 1568 mV -> 208 of 440 = 47.3 % */
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OK, moisture_percent(1568, DRY, WET, &pct));
    TEST_ASSERT_EQUAL_UINT8(47, pct);
}

static void test_percent_rounds_to_nearest(void)
{
    uint8_t pct;
    /* span 300 mV: 1 % = 3 mV. 1.5 mV below dry is 0.5 % -> rounds to 1 */
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OK, moisture_percent(1999, 2000, 1700, &pct));
    TEST_ASSERT_EQUAL_UINT8(0, pct); /* 1 mV = 0.33 % */
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OK, moisture_percent(1998, 2000, 1700, &pct));
    TEST_ASSERT_EQUAL_UINT8(1, pct); /* 2 mV = 0.67 % */
}

static void test_percent_clamped_beyond_the_points(void)
{
    uint8_t pct;
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OK, moisture_percent(DRY + 50, DRY, WET, &pct));
    TEST_ASSERT_EQUAL_UINT8(0, pct); /* drier than the dry point */
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OK, moisture_percent(WET - 50, DRY, WET, &pct));
    TEST_ASSERT_EQUAL_UINT8(100, pct); /* wetter than the wet point */
}

static void test_percent_without_calibration_or_valid_reading(void)
{
    uint8_t pct = 77;
    TEST_ASSERT_EQUAL(MOISTURE_PCT_NOT_CALIBRATED,
                      moisture_percent(1500, DRY, MOISTURE_CAL_UNSET, &pct));
    TEST_ASSERT_EQUAL(MOISTURE_PCT_NOT_CALIBRATED, moisture_percent(1500, WET, DRY, &pct));
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OUT_OF_RANGE, moisture_percent(40, DRY, WET, &pct));
    TEST_ASSERT_EQUAL(MOISTURE_PCT_OUT_OF_RANGE, moisture_percent(3200, DRY, WET, &pct));
    TEST_ASSERT_EQUAL_UINT8(77, pct); /* untouched */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_point_is_the_rounded_mean);
    RUN_TEST(test_point_refused_when_spread_too_wide);
    RUN_TEST(test_point_refused_outside_valid_range);
    RUN_TEST(test_point_from_nothing);
    RUN_TEST(test_pair_needs_both_points_and_100_mv);
    RUN_TEST(test_percent_at_the_points_and_between);
    RUN_TEST(test_percent_rounds_to_nearest);
    RUN_TEST(test_percent_clamped_beyond_the_points);
    RUN_TEST(test_percent_without_calibration_or_valid_reading);
    return UNITY_END();
}
