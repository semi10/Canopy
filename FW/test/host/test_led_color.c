/* PC tests for led_color.c: the RGB moisture gradient (FW task 1.8). */
#include "led_color.h"
#include "unity.h"

#define B 100 /* brightness */
#define G 50  /* green scale, % */
#define Y 80  /* yellow point, % */
#define C 55  /* critical, % */

void setUp(void) {}
void tearDown(void) {}

static void assert_rgb(led_rgb_t c, uint8_t r, uint8_t g, uint8_t b)
{
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(r, c.r, "red");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(g, c.g, "green");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(b, c.b, "blue");
}

static void test_full_is_green(void)
{
    assert_rgb(led_color_moisture(100, C, Y, B, 100), 0, B, 0);
    assert_rgb(led_color_moisture(100, C, Y, B, G), 0, B * G / 100, 0);
}

static void test_yellow_at_the_yellow_point(void)
{
    assert_rgb(led_color_moisture(Y, C, Y, B, 100), B, B, 0);
    assert_rgb(led_color_moisture(Y, C, Y, B, G), B, B * G / 100, 0);
    assert_rgb(led_color_moisture(Y, 30, Y, B, 100), B, B, 0); /* whatever critical is */
}

static void test_halfway_in_each_half(void)
{
    assert_rgb(led_color_moisture(90, C, Y, B, 100), B / 2, B, 0);   /* green to yellow */
    led_rgb_t c = led_color_moisture(67, C, Y, B, 100);              /* yellow to red: 12 of 25 */
    TEST_ASSERT_EQUAL_UINT8(B, c.r);
    TEST_ASSERT_UINT8_WITHIN(1, B * 12 / 25, c.g);
}

static void test_at_and_below_critical_is_red(void)
{
    assert_rgb(led_color_moisture(C, C, Y, B, G), B, 0, 0);
    assert_rgb(led_color_moisture(C - 1, C, Y, B, G), B, 0, 0);
    assert_rgb(led_color_moisture(0, C, Y, B, G), B, 0, 0);
}

static void test_just_above_critical_is_almost_red(void)
{
    led_rgb_t c = led_color_moisture(C + 1, C, Y, B, 100);
    TEST_ASSERT_EQUAL_UINT8(B, c.r);
    TEST_ASSERT_LESS_THAN_UINT8(6, c.g);
}

static void test_green_rises_and_red_falls_with_moisture(void)
{
    led_rgb_t prev = led_color_moisture(C + 1, C, Y, B, 100);
    for (int p = C + 2; p <= 100; p++) {
        led_rgb_t c = led_color_moisture((uint8_t)p, C, Y, B, 100);
        TEST_ASSERT_TRUE(c.g >= prev.g);
        TEST_ASSERT_TRUE(c.r <= prev.r);
        TEST_ASSERT_EQUAL_UINT8(0, c.b);
        prev = c;
    }
}

static void test_yellow_not_above_critical_falls_back_to_halfway(void)
{
    /* Critical 85: no room for yellow at 80, so yellow at (85 + 100) / 2 = 92. */
    assert_rgb(led_color_moisture(92, 85, Y, B, 100), B, B, 0);
    assert_rgb(led_color_moisture(80, 85, Y, B, 100), B, 0, 0);     /* below critical: red */
    assert_rgb(led_color_moisture(65, 30, 100, B, 100), B, B, 0);   /* yellow 100: halfway */
    assert_rgb(led_color_moisture(65, 30, 30, B, 100), B, B, 0);    /* yellow = critical */
}

static void test_out_of_range_inputs(void)
{
    assert_rgb(led_color_moisture(150, C, Y, B, G), 0, B * G / 100, 0); /* > 100 % */
    assert_rgb(led_color_moisture(50, 100, Y, B, G), B, 0, 0);          /* critical 100 % */
    assert_rgb(led_color_moisture(50, 200, Y, B, G), B, 0, 0);          /* critical > 100 % */
    assert_rgb(led_color_moisture(100, 0, Y, B, 200), 0, B, 0);         /* scale > 100 % */
    assert_rgb(led_color_moisture(100, C, Y, 0, G), 0, 0, 0);           /* brightness 0 */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_full_is_green);
    RUN_TEST(test_yellow_at_the_yellow_point);
    RUN_TEST(test_halfway_in_each_half);
    RUN_TEST(test_at_and_below_critical_is_red);
    RUN_TEST(test_just_above_critical_is_almost_red);
    RUN_TEST(test_green_rises_and_red_falls_with_moisture);
    RUN_TEST(test_yellow_not_above_critical_falls_back_to_halfway);
    RUN_TEST(test_out_of_range_inputs);
    return UNITY_END();
}
