/* Log transfer messages (System/PROTOCOL.md). The example messages are also in the Host's
 * canopy-proto tests: change both together. */
#include "ble_log.h"
#include "flashlog_record.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static ble_log_request_t r;

static void test_fetch(void)
{
    const uint8_t b[BLE_LOG_REQUEST_LEN] = {1, 5, 1, 0, 0x04, 0x03, 0x02, 0x01, 100, 0, 0, 0};
    TEST_ASSERT_EQUAL(BLE_CODE_OK, ble_log_request_decode(b, sizeof b, &r));
    TEST_ASSERT_EQUAL(5, r.number);
    TEST_ASSERT_EQUAL(BLE_LOG_FETCH, r.op);
    TEST_ASSERT_EQUAL_UINT32(16909060, r.from);
    TEST_ASSERT_EQUAL_UINT32(100, r.count);
    TEST_ASSERT_EQUAL(BLE_CODE_MALFORMED, ble_log_request_decode(b, sizeof b - 1, &r));
}

static void test_others(void)
{
    uint8_t b[] = {1, 6, 2};
    TEST_ASSERT_EQUAL(BLE_CODE_OK, ble_log_request_decode(b, sizeof b, &r));
    TEST_ASSERT_EQUAL(BLE_LOG_CANCEL, r.op);
    b[2] = 3;
    TEST_ASSERT_EQUAL(BLE_CODE_UNKNOWN_OP, ble_log_request_decode(b, sizeof b, &r));
    b[0] = 2;
    TEST_ASSERT_EQUAL(BLE_CODE_VERSION, ble_log_request_decode(b, sizeof b, &r));
    TEST_ASSERT_EQUAL(6, r.number);
}

static void test_batches_fill_the_notification(void)
{
    TEST_ASSERT_EQUAL(BLE_LOG_REC_SIZE, FLASHLOG_REC_SIZE);
    TEST_ASSERT_EQUAL(1, ble_log_batch_size(23));
    TEST_ASSERT_EQUAL(1, ble_log_batch_size(38));
    TEST_ASSERT_EQUAL(2, ble_log_batch_size(39));
    TEST_ASSERT_EQUAL(15, ble_log_batch_size(256));
    TEST_ASSERT_EQUAL(15, ble_log_batch_size(517));
}

static void test_messages(void)
{
    static const uint8_t head[] = {1, 5, 0, 15};
    static const uint8_t end[] = {1, 5, 1, 19, 0x2c, 0x01, 0, 0, 0x04, 0x03, 0x02, 0x01};
    uint8_t got[BLE_LOG_END_LEN];
    ble_log_batch_header(5, 15, got);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(head, got, sizeof head);
    ble_log_end_encode(5, BLE_CODE_LOG_REPLACED, 300, 16909060, got);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(end, got, sizeof end);
}

static void test_sample_with_its_percent(void)
{
    /* the same record is in the Host's tests */
    static const uint8_t want[FLASHLOG_REC_SIZE] = {7, 0, 0, 0, 0x62, 0x99, 0x32, 0x6b,
                                                    0xa6, 0x06, 47, 1, 1, 0x02, 0x81, 0x35};
    flashlog_rec_t rec = {.seq = 7, .time = 1798478178, .data = flashlog_sample_data(1702, 47),
                          .type = FLASHLOG_SAMPLE, .flags = flashlog_status_flags(FLASHLOG_ST_NOT_NEEDED)};
    uint8_t got[FLASHLOG_REC_SIZE];
    flashlog_rec_encode(&rec, got);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, got, FLASHLOG_REC_SIZE);
    TEST_ASSERT_EQUAL(1702, flashlog_sample_mv(rec.data));
    TEST_ASSERT_EQUAL(47, flashlog_sample_pct(rec.data));
    TEST_ASSERT_EQUAL(0, flashlog_sample_pct(flashlog_sample_data(1702, 0)));
    TEST_ASSERT_EQUAL(-1, flashlog_sample_pct(flashlog_sample_data(1702, -1)));
    TEST_ASSERT_EQUAL(-1, flashlog_sample_pct(1702)); /* written before the % was stored */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_fetch);
    RUN_TEST(test_others);
    RUN_TEST(test_batches_fill_the_notification);
    RUN_TEST(test_messages);
    RUN_TEST(test_sample_with_its_percent);
    return UNITY_END();
}
