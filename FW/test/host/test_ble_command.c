/* Commands, results and Settings (System/PROTOCOL.md). The example messages are also in
 * the Host's canopy-proto tests: change both together. */
#include "ble_command.h"

#include <string.h>

#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static ble_command_t c;

static ble_code_t dec(const uint8_t *b, size_t n) { return ble_command_decode(b, n, &c); }

static void test_set_time(void)
{
    const uint8_t b[] = {1, 7, 1, 0x62, 0x99, 0x32, 0x6b};
    TEST_ASSERT_EQUAL(BLE_CODE_OK, dec(b, sizeof b));
    TEST_ASSERT_EQUAL(7, c.number);
    TEST_ASSERT_EQUAL(BLE_OP_SET_TIME, c.op);
    TEST_ASSERT_EQUAL_UINT32(1798478178, c.unix_s);
    TEST_ASSERT_EQUAL(BLE_CODE_MALFORMED, dec(b, sizeof b - 1));
}

static void test_calibrate(void)
{
    uint8_t b[] = {1, 8, 5, 1};
    TEST_ASSERT_EQUAL(BLE_CODE_OK, dec(b, 4));
    TEST_ASSERT_EQUAL(1, c.cal_wet);
    TEST_ASSERT_EQUAL(BLE_CODE_MALFORMED, dec(b, 3));
    b[3] = 2;
    TEST_ASSERT_EQUAL(BLE_CODE_MALFORMED, dec(b, 4));
}

static void test_change_settings(void)
{
    uint8_t b[] = {1, 9, 6, 0x3f, 1, 45, 2, 0x2c, 0x01, 0x64, 0x00, 0x14, 0x00};
    static const uint16_t want[] = {1, 45, 300, 100, 20, 2}; /* by setting id */
    TEST_ASSERT_EQUAL(BLE_CODE_OK, dec(b, sizeof b));
    TEST_ASSERT_EQUAL(0x3f, c.mask);
    TEST_ASSERT_EQUAL_UINT16_ARRAY(want, c.value, BLE_CHANGEABLE);
    TEST_ASSERT_EQUAL(BLE_CODE_MALFORMED, dec(b, sizeof b - 1));
    b[3] = 0x40; /* a calibration point cannot be set by command */
    TEST_ASSERT_EQUAL(BLE_CODE_MALFORMED, dec(b, sizeof b));
}

static void test_ac(void)
{
    const uint8_t good[] = {1, 12, 10, 2, 1, 22, 2}; /* switch over, cool, 22 C, high */
    TEST_ASSERT_EQUAL(BLE_CODE_OK, dec(good, sizeof good));
    TEST_ASSERT_EQUAL(BLE_AC_SWITCH, c.ac_power);
    TEST_ASSERT_EQUAL(1, c.ac_mode);
    TEST_ASSERT_EQUAL(22, c.ac_temp_c);
    TEST_ASSERT_EQUAL(2, c.ac_fan);
    TEST_ASSERT_EQUAL(BLE_CODE_MALFORMED, dec(good, sizeof good - 1));
    static const uint8_t bad[][2] = {{3, 3}, {4, 0}, {4, 6}, {4, 7}, {5, 15}, {5, 31}, {6, 4}};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        uint8_t b[sizeof good];
        memcpy(b, good, sizeof good);
        b[bad[i][0]] = bad[i][1];
        TEST_ASSERT_EQUAL(BLE_CODE_MALFORMED, dec(b, sizeof b));
    }
}

static void test_the_rest(void)
{
    uint8_t b[] = {1, 10, 0, 99}; /* a longer message is fine */
    static const uint8_t plain[] = {BLE_OP_ACK, BLE_OP_WATER, BLE_OP_STOP, BLE_OP_CLEAR_RESET,
                                    BLE_OP_LOG_REFORMAT, BLE_OP_FLOW_RUN};
    for (size_t i = 0; i < sizeof plain; i++) {
        b[2] = plain[i];
        TEST_ASSERT_EQUAL(BLE_CODE_OK, dec(b, 3));
        TEST_ASSERT_EQUAL(BLE_CODE_OK, dec(b, 4));
        TEST_ASSERT_EQUAL(plain[i], c.op);
    }
    b[2] = 0;
    TEST_ASSERT_EQUAL(BLE_CODE_UNKNOWN_OP, dec(b, 4));
    b[2] = 11;
    TEST_ASSERT_EQUAL(BLE_CODE_UNKNOWN_OP, dec(b, 4));
}

static void test_another_version_can_still_be_answered(void)
{
    const uint8_t b[] = {2, 11, 1};
    TEST_ASSERT_EQUAL(BLE_CODE_VERSION, dec(b, sizeof b));
    TEST_ASSERT_EQUAL(11, c.number);
    TEST_ASSERT_EQUAL(1, c.op);
}

static void test_result(void)
{
    static const uint8_t want[BLE_RESULT_LEN] = {1, 9, 6, 9, 2, 0, 0x77, 0x01};
    uint8_t got[BLE_RESULT_LEN];
    ble_result_encode(9, BLE_OP_CHANGE_SETTINGS, BLE_CODE_RUN_TOO_LONG, 2, 375, got);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, got, BLE_RESULT_LEN);
}

static void test_settings(void)
{
    static const uint16_t v[BLE_SETTINGS_COUNT] = {1, 45, 300, 100, 20, 2, 1900, 1645};
    static const uint8_t want[BLE_SETTINGS_LEN] = {1, 1, 45, 2, 0x2c, 0x01, 0x64, 0x00,
                                                   0x14, 0x00, 0x6c, 0x07, 0x6d, 0x06};
    uint8_t got[BLE_SETTINGS_LEN];
    ble_settings_encode(v, got);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, got, BLE_SETTINGS_LEN);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_set_time);
    RUN_TEST(test_calibrate);
    RUN_TEST(test_change_settings);
    RUN_TEST(test_ac);
    RUN_TEST(test_the_rest);
    RUN_TEST(test_another_version_can_still_be_answered);
    RUN_TEST(test_result);
    RUN_TEST(test_settings);
    return UNITY_END();
}
