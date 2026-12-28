/* PC tests for the clock's pure rules (FW task 4.3, System ADR-012). */
#include <string.h>

#include "clock_rule.h"
#include "unity.h"

#define T0 1798761600u /* 2027-01-01 00:00:00 UTC */
#define US 1000000LL

void setUp(void) {}
void tearDown(void) {}

static clock_set_result_t set_from(int64_t old_us, uint32_t new_s)
{
    return clock_rule(true, old_us, new_s);
}

static void test_the_first_set_is_logged(void)
{
    clock_set_result_t r = clock_rule(false, 0, T0);
    TEST_ASSERT_EQUAL(CLOCK_SET_FIRST, r.kind);
    TEST_ASSERT_EQUAL(0, r.correction_s);
    /* whatever the system clock said before (1970 plus the uptime) */
    TEST_ASSERT_EQUAL(CLOCK_SET_FIRST, clock_rule(false, 5000 * US, T0).kind);
}

static void test_a_set_within_2_s_is_silent(void)
{
    TEST_ASSERT_EQUAL(CLOCK_SET_ADJUST, set_from((int64_t)T0 * US, T0).kind);
    clock_set_result_t r = set_from((int64_t)T0 * US - 2 * US, T0); /* exactly +2 s */
    TEST_ASSERT_EQUAL(CLOCK_SET_ADJUST, r.kind);
    TEST_ASSERT_EQUAL(2000, r.correction_ms);
    TEST_ASSERT_EQUAL(2, r.correction_s);
    r = set_from((int64_t)T0 * US + 2 * US, T0); /* exactly -2 s */
    TEST_ASSERT_EQUAL(CLOCK_SET_ADJUST, r.kind);
    TEST_ASSERT_EQUAL(-2000, r.correction_ms);
    /* the sub-second part of the old clock counts */
    r = set_from((int64_t)T0 * US - 1999400, T0);
    TEST_ASSERT_EQUAL(CLOCK_SET_ADJUST, r.kind);
    TEST_ASSERT_EQUAL(1999, r.correction_ms);
}

static void test_a_set_over_2_s_is_a_jump(void)
{
    clock_set_result_t r = set_from((int64_t)T0 * US - 2001000, T0);
    TEST_ASSERT_EQUAL(CLOCK_SET_JUMP, r.kind);
    TEST_ASSERT_EQUAL(2001, r.correction_ms);
    TEST_ASSERT_EQUAL(2, r.correction_s);
    r = set_from((int64_t)T0 * US + 2001000, T0);
    TEST_ASSERT_EQUAL(CLOCK_SET_JUMP, r.kind);
    TEST_ASSERT_EQUAL(-2, r.correction_s);
    /* an hour back (a PC on the wrong time zone) */
    r = set_from((int64_t)(T0 + 3600) * US, T0);
    TEST_ASSERT_EQUAL(CLOCK_SET_JUMP, r.kind);
    TEST_ASSERT_EQUAL(-3600, r.correction_s);
    /* rounding to whole seconds */
    TEST_ASSERT_EQUAL(3, set_from((int64_t)T0 * US - 2500 * 1000, T0).correction_s);
    TEST_ASSERT_EQUAL(-3, set_from((int64_t)T0 * US + 2500 * 1000, T0).correction_s);
}

static void test_a_jump_from_1970_fits_the_record(void)
{
    /* a clock set but somehow at 1970 still gives a correction that fits an int32 */
    clock_set_result_t r = set_from(10 * US, UINT32_MAX);
    TEST_ASSERT_EQUAL(CLOCK_SET_JUMP, r.kind);
    TEST_ASSERT_EQUAL(INT32_MAX, r.correction_s);
}

static void test_a_time_before_2026_is_refused(void)
{
    TEST_ASSERT_EQUAL(CLOCK_SET_REFUSED, clock_rule(false, 0, 0).kind);
    TEST_ASSERT_EQUAL(CLOCK_SET_REFUSED, clock_rule(false, 0, 1).kind);
    TEST_ASSERT_EQUAL(CLOCK_SET_REFUSED, clock_rule(false, 0, CLOCK_MIN_UNIX - 1).kind);
    TEST_ASSERT_EQUAL(CLOCK_SET_REFUSED, set_from((int64_t)T0 * US, 1000).kind);
    TEST_ASSERT_EQUAL(CLOCK_SET_FIRST, clock_rule(false, 0, CLOCK_MIN_UNIX).kind);
}

static void test_the_anchor_restores_the_time(void)
{
    clock_anchor_t a;
    clock_anchor_make(&a, (uint64_t)T0 * US + 123456, 5000 * US);
    uint64_t t = 0;
    TEST_ASSERT_TRUE(clock_anchor_restore(&a, 5000 * US + 61 * US + 7, &t));
    TEST_ASSERT_EQUAL_UINT64((uint64_t)T0 * US + 123456 + 61 * US + 7, t);
    TEST_ASSERT_TRUE(clock_anchor_restore(&a, 5000 * US, &t)); /* no time passed */
    TEST_ASSERT_EQUAL_UINT64((uint64_t)T0 * US + 123456, t);
}

static void test_a_damaged_anchor_is_not_used(void)
{
    clock_anchor_t a;
    clock_anchor_make(&a, (uint64_t)T0 * US, 5000 * US);
    uint64_t t = 42;
    const uint8_t *bytes = (const uint8_t *)&a;
    for (size_t i = 0; i < sizeof a; i++) {
        for (int bit = 0; bit < 8; bit++) {
            clock_anchor_t d = a;
            ((uint8_t *)&d)[i] = bytes[i] ^ (uint8_t)(1u << bit);
            TEST_ASSERT_FALSE_MESSAGE(clock_anchor_restore(&d, 6000 * US, &t), "a flipped bit passed");
        }
    }
    TEST_ASSERT_EQUAL_UINT64(42, t); /* untouched */
}

static void test_random_memory_is_not_an_anchor(void)
{
    /* RTC memory after a power-on: random. */
    uint32_t x = 12345;
    int accepted = 0;
    for (int n = 0; n < 100000; n++) {
        clock_anchor_t a;
        uint8_t *b = (uint8_t *)&a;
        for (size_t i = 0; i < sizeof a; i++) {
            x = x * 1103515245u + 12345u;
            b[i] = (uint8_t)(x >> 16);
        }
        uint64_t t;
        accepted += clock_anchor_restore(&a, 6000 * US, &t);
    }
    TEST_ASSERT_EQUAL(0, accepted);
    clock_anchor_t z;
    memset(&z, 0, sizeof z);
    uint64_t t;
    TEST_ASSERT_FALSE(clock_anchor_restore(&z, 6000 * US, &t));
    memset(&z, 0xFF, sizeof z);
    TEST_ASSERT_FALSE(clock_anchor_restore(&z, 6000 * US, &t));
}

static void test_a_cleared_anchor_is_not_used(void)
{
    clock_anchor_t a;
    clock_anchor_make(&a, (uint64_t)T0 * US, 5000 * US);
    clock_anchor_clear(&a);
    uint64_t t;
    TEST_ASSERT_FALSE(clock_anchor_restore(&a, 6000 * US, &t));
}

static void test_an_rtc_timer_that_went_back_is_not_trusted(void)
{
    /* the RTC timer restarted (a power-on) but RTC memory kept the anchor */
    clock_anchor_t a;
    clock_anchor_make(&a, (uint64_t)T0 * US, 5000 * US);
    uint64_t t;
    TEST_ASSERT_FALSE(clock_anchor_restore(&a, 4999 * US, &t));
    TEST_ASSERT_FALSE(clock_anchor_restore(&a, 0, &t));
}

static void test_an_anchor_before_2026_is_not_used(void)
{
    clock_anchor_t a;
    clock_anchor_make(&a, 100 * US, 5000 * US); /* a valid check, but 1970 */
    uint64_t t;
    TEST_ASSERT_FALSE(clock_anchor_restore(&a, 6000 * US, &t));
    clock_anchor_make(&a, (uint64_t)UINT32_MAX * US, 5000 * US); /* past 2106 once restored */
    TEST_ASSERT_FALSE(clock_anchor_restore(&a, 6000 * US, &t));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_the_first_set_is_logged);
    RUN_TEST(test_a_set_within_2_s_is_silent);
    RUN_TEST(test_a_set_over_2_s_is_a_jump);
    RUN_TEST(test_a_jump_from_1970_fits_the_record);
    RUN_TEST(test_a_time_before_2026_is_refused);
    RUN_TEST(test_the_anchor_restores_the_time);
    RUN_TEST(test_a_damaged_anchor_is_not_used);
    RUN_TEST(test_random_memory_is_not_an_anchor);
    RUN_TEST(test_a_cleared_anchor_is_not_used);
    RUN_TEST(test_an_rtc_timer_that_went_back_is_not_trusted);
    RUN_TEST(test_an_anchor_before_2026_is_not_used);
    return UNITY_END();
}
