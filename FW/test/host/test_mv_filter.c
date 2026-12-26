/* PC tests for moisture sample averaging (components/moisture/mv_filter.c). */
#include "mv_filter.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_constant_input(void)
{
    uint16_t mv[32];
    for (int i = 0; i < 32; i++) {
        mv[i] = 1786;
    }
    TEST_ASSERT_EQUAL_UINT16(1786, mv_trimmed_mean(mv, 32, 4));
}

static void test_outliers_are_dropped(void)
{
    /* 4 spikes each way must not move the result at all */
    uint16_t mv[12] = {1500, 0, 1500, 4095, 1500, 0, 1500, 4095, 0, 4095, 0, 4095};
    TEST_ASSERT_EQUAL_UINT16(1500, mv_trimmed_mean(mv, 12, 4));
}

static void test_mean_of_the_middle_rounded(void)
{
    uint16_t mv[6] = {10, 1, 2, 3, 4, 100}; /* sorted 1 2 3 4 10 100, trim 1: 2 3 4 10 */
    TEST_ASSERT_EQUAL_UINT16(5, mv_trimmed_mean(mv, 6, 1)); /* 19 / 4 = 4.75 -> 5 */
    uint16_t two[2] = {1, 2};
    TEST_ASSERT_EQUAL_UINT16(2, mv_trimmed_mean(two, 2, 0)); /* 1.5 rounds up */
}

static void test_sorts_in_place(void)
{
    uint16_t mv[5] = {5, 3, 4, 1, 2};
    mv_trimmed_mean(mv, 5, 0);
    for (int i = 0; i < 5; i++) {
        TEST_ASSERT_EQUAL_UINT16(i + 1, mv[i]); /* the caller reads min and max from here */
    }
}

static void test_no_overflow_at_full_scale(void)
{
    uint16_t mv[64];
    for (int i = 0; i < 64; i++) {
        mv[i] = 65535;
    }
    TEST_ASSERT_EQUAL_UINT16(65535, mv_trimmed_mean(mv, 64, 0));
}

static void test_nothing_left(void)
{
    uint16_t mv[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    TEST_ASSERT_EQUAL_UINT16(0, mv_trimmed_mean(mv, 8, 4));
    TEST_ASSERT_EQUAL_UINT16(0, mv_trimmed_mean(mv, 0, 0));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_constant_input);
    RUN_TEST(test_outliers_are_dropped);
    RUN_TEST(test_mean_of_the_middle_rounded);
    RUN_TEST(test_sorts_in_place);
    RUN_TEST(test_no_overflow_at_full_scale);
    RUN_TEST(test_nothing_left);
    return UNITY_END();
}
