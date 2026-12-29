/* PC tests: the flash log record of each watering log entry (FW task 4.4, PROTOCOL.md). */
#include "unity.h"
#include "watering_record.h"

void setUp(void) {}
void tearDown(void) {}

static watering_record_t rec(watering_log_type_t t, watering_by_t by, uint32_t sample)
{
    watering_log_t e = {.type = t, .by = by};
    return watering_log_record(&e, sample);
}

static void test_samples_carry_the_raw_reading_and_their_status(void)
{
    static const struct {
        watering_log_type_t t;
        flashlog_status_t st;
    } k[] = {
        {WATERING_LOG_SAMPLE_NOT_NEEDED, FLASHLOG_ST_NOT_NEEDED},
        {WATERING_LOG_SAMPLE_BLOCKED, FLASHLOG_ST_NOT_READY},
        {WATERING_LOG_SAMPLE_LIMITED, FLASHLOG_ST_LIMITED},
        {WATERING_LOG_SAMPLE_TRIGGERED, FLASHLOG_ST_TRIGGERED},
        {WATERING_LOG_CHECK_OK, FLASHLOG_ST_WATERING_OK},
        {WATERING_LOG_CHECK_FAILED, FLASHLOG_ST_FAILED},
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        watering_record_t r = rec(k[i].t, WATERING_BY_C6, 1645);
        TEST_ASSERT_EQUAL(FLASHLOG_SAMPLE, r.type);
        TEST_ASSERT_EQUAL_UINT32(1645, r.data);
        flashlog_rec_t fr = {.type = r.type, .flags = r.flags};
        TEST_ASSERT_EQUAL(k[i].st, flashlog_status(&fr));
        TEST_ASSERT_EQUAL(0, r.flags & FLASHLOG_FLAG_UNSYNCED); /* the log adds it */
        uint32_t with_pct = flashlog_sample_data(1645, 47);
        TEST_ASSERT_EQUAL_UINT32(with_pct, rec(k[i].t, WATERING_BY_C6, with_pct).data);
    }
    TEST_ASSERT_EQUAL_UINT32(0, rec(WATERING_LOG_SAMPLE_BLOCKED, WATERING_BY_C6, 0).data); /* read failed */
}

static void test_events_carry_who_acted(void)
{
    static const struct {
        watering_log_type_t t;
        flashlog_type_t type;
    } k[] = {
        {WATERING_LOG_AUTO_STOPPED, FLASHLOG_AUTO_STOPPED},
        {WATERING_LOG_FAULT_ACK, FLASHLOG_FAULT_ACK},
        {WATERING_LOG_MANUAL_START, FLASHLOG_MANUAL_START},
        {WATERING_LOG_MANUAL_STOP, FLASHLOG_MANUAL_STOP},
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        TEST_ASSERT_EQUAL(k[i].type, rec(k[i].t, WATERING_BY_BUTTON, 1645).type);
        TEST_ASSERT_EQUAL_UINT32(FLASHLOG_BY_BUTTON, rec(k[i].t, WATERING_BY_BUTTON, 1645).data);
        TEST_ASSERT_EQUAL_UINT32(FLASHLOG_BY_HOST, rec(k[i].t, WATERING_BY_HOST, 0).data);
        TEST_ASSERT_EQUAL(0, rec(k[i].t, WATERING_BY_HOST, 0).flags);
    }
    /* a manual run that ran its time: stopped by the C6 */
    TEST_ASSERT_EQUAL_UINT32(FLASHLOG_BY_C6, rec(WATERING_LOG_MANUAL_STOP, WATERING_BY_C6, 0).data);
}

static void test_plain_events_have_no_data(void)
{
    static const struct {
        watering_log_type_t t;
        flashlog_type_t type;
    } k[] = {
        {WATERING_LOG_AUTO_DONE, FLASHLOG_AUTO_DONE},
        {WATERING_LOG_WARNING_RAISED, FLASHLOG_WARNING_RAISED},
        {WATERING_LOG_WARNING_CLEARED, FLASHLOG_WARNING_CLEARED},
        {WATERING_LOG_GUARD_STOP, FLASHLOG_GUARD_STOP},
        {WATERING_LOG_PUMP_FAILED, FLASHLOG_PUMP_FAILED},
        {WATERING_LOG_STATE_LOST, FLASHLOG_STATE_LOST},
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        watering_record_t r = rec(k[i].t, WATERING_BY_C6, 1645); /* the mV is not theirs */
        TEST_ASSERT_EQUAL(k[i].type, r.type);
        TEST_ASSERT_EQUAL_UINT32(0, r.data);
        TEST_ASSERT_EQUAL(0, r.flags);
    }
}

static void test_every_entry_has_its_own_record(void)
{
    uint32_t seen[WATERING_LOG_STATE_LOST + 1];
    for (int t = 0; t <= WATERING_LOG_STATE_LOST; t++) {
        watering_record_t r = rec((watering_log_type_t)t, WATERING_BY_C6, 1000);
        TEST_ASSERT_NOT_EQUAL(0, r.type);
        seen[t] = (uint32_t)r.type << 8 | r.flags;
        for (int u = 0; u < t; u++) {
            TEST_ASSERT_NOT_EQUAL_MESSAGE(seen[u], seen[t], "two entries give the same record");
        }
    }
}

static void test_who_matches_the_protocol(void)
{
    /* PROTOCOL.md: 0 the C6, 1 button, 2 Host, 3 console, 4 other */
    TEST_ASSERT_EQUAL(0, watering_by_record(WATERING_BY_C6));
    TEST_ASSERT_EQUAL(1, watering_by_record(WATERING_BY_BUTTON));
    TEST_ASSERT_EQUAL(2, watering_by_record(WATERING_BY_HOST));
    TEST_ASSERT_EQUAL(3, watering_by_record(WATERING_BY_CONSOLE));
    TEST_ASSERT_EQUAL(4, watering_by_record(WATERING_BY_OTHER));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_samples_carry_the_raw_reading_and_their_status);
    RUN_TEST(test_events_carry_who_acted);
    RUN_TEST(test_plain_events_have_no_data);
    RUN_TEST(test_every_entry_has_its_own_record);
    RUN_TEST(test_who_matches_the_protocol);
    return UNITY_END();
}
