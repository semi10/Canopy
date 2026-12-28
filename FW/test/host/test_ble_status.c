/* The Status message (System/PROTOCOL.md). The same example bytes are in the Host's
 * canopy-proto tests: change both together. */
#include "ble_status.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_example_message(void)
{
    const ble_status_t s = {
        .pct = 47, .mv = 1702, .age_s = 12, .flags = BLE_ST_LIMIT_WARNING | BLE_ST_CHECK_DUE,
        .blockers = 0x60, .pump = BLE_PUMP_MANUAL, .runs_24h = 1, .pump_elapsed_ds = 15,
        .pump_planned_ds = 300, .next_hourly_s = 3541, .check_s = BLE_NONE_U16, .cal_count = 2,
        .cal_wet = 1, .cal_code = 12, .cal_mv = 1645, .cal_spread_mv = 23, .clock_s = 1798478178,
        .uptime_s = 86400, .log_oldest = 1, .log_newest = 16909060,
    };
    static const uint8_t want[BLE_STATUS_LEN] = {
        0x01, 0x2f, 0xa6, 0x06, 0x0c, 0x00, 0x10, 0x01, 0x60, 0x00, 0x02, 0x01,
        0x0f, 0x00, 0x2c, 0x01, 0xd5, 0x0d, 0xff, 0xff, 0x02, 0x01, 0x0c, 0x00,
        0x6d, 0x06, 0x17, 0x00, 0x62, 0x99, 0x32, 0x6b, 0x80, 0x51, 0x01, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x04, 0x03, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00,
    };
    uint8_t got[BLE_STATUS_LEN];
    ble_status_encode(&s, got);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, got, BLE_STATUS_LEN);
}

static void test_durations_never_read_as_none(void)
{
    TEST_ASSERT_EQUAL(0, ble_u16_sat(-5));
    TEST_ASSERT_EQUAL(3600, ble_u16_sat(3600));
    TEST_ASSERT_EQUAL(65534, ble_u16_sat(65534));
    TEST_ASSERT_EQUAL(65534, ble_u16_sat(65535));
    TEST_ASSERT_EQUAL(65534, ble_u16_sat(10000000));
}

static void test_only_real_changes_are_told(void)
{
    ble_status_t a = {.pct = 47, .check_s = 900, .clock_s = 1798478178, .log_newest = 9};
    ble_status_t b = a;
    b.age_s = 30;
    b.pump_elapsed_ds = 5;
    b.next_hourly_s = 100;
    b.check_s = 870;
    b.clock_s += 30;
    b.uptime_s = 30;
    TEST_ASSERT_TRUE(ble_status_same(&a, &b)); /* time went by */
    b = a;
    b.reading_ms = 60000; /* a new reading with the same value */
    TEST_ASSERT_FALSE(ble_status_same(&a, &b));
    b = a;
    b.flags = BLE_ST_FAULT;
    TEST_ASSERT_FALSE(ble_status_same(&a, &b));
    b = a;
    b.check_s = BLE_NONE_U16;
    TEST_ASSERT_FALSE(ble_status_same(&a, &b));
    b = a;
    b.clock_s = 0;
    TEST_ASSERT_FALSE(ble_status_same(&a, &b));
    b = a;
    b.cal_count = 1;
    TEST_ASSERT_FALSE(ble_status_same(&a, &b));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_example_message);
    RUN_TEST(test_durations_never_read_as_none);
    RUN_TEST(test_only_real_changes_are_told);
    return UNITY_END();
}
