/* PC tests for led_color.c: the RGB moisture gradient (FW task 1.8). */
#include "led_color.h"
#include "unity.h"

#define B 100 /* brightness */
#define G 50  /* green scale, % */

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
    assert_rgb(led_color_moisture(100, 30, B, 100), 0, B, 0);
    assert_rgb(led_color_moisture(100, 30, B, G), 0, B * G / 100, 0);
}

static void test_midpoint_is_yellow(void)
{
    /* Halfway between critical (30) and 100: 65 %. */
    assert_rgb(led_color_moisture(65, 30, B, 100), B, B, 0);
    assert_rgb(led_color_moisture(65, 30, B, G), B, B * G / 100, 0);
}

static void test_at_and_below_critical_is_red(void)
{
    assert_rgb(led_color_moisture(30, 30, B, G), B, 0, 0);
    assert_rgb(led_color_moisture(29, 30, B, G), B, 0, 0);
    assert_rgb(led_color_moisture(0, 30, B, G), B, 0, 0);
}

static void test_just_above_critical_is_almost_red(void)
{
    led_rgb_t c = led_color_moisture(31, 30, B, 100);
    TEST_ASSERT_EQUAL_UINT8(B, c.r);
    TEST_ASSERT_LESS_THAN_UINT8(5, c.g);
}

static void test_green_rises_and_red_falls_with_moisture(void)
{
    led_rgb_t prev = led_color_moisture(31, 30, B, 100);
    for (int p = 32; p <= 100; p++) {
        led_rgb_t c = led_color_moisture((uint8_t)p, 30, B, 100);
        TEST_ASSERT_TRUE(c.g >= prev.g);
        TEST_ASSERT_TRUE(c.r <= prev.r);
        TEST_ASSERT_EQUAL_UINT8(0, c.b);
        prev = c;
    }
}

static void test_out_of_range_inputs(void)
{
    assert_rgb(led_color_moisture(150, 30, B, G), 0, B * G / 100, 0); /* > 100 % */
    assert_rgb(led_color_moisture(50, 100, B, G), B, 0, 0);            /* critical 100 % */
    assert_rgb(led_color_moisture(50, 200, B, G), B, 0, 0);            /* critical > 100 % */
    assert_rgb(led_color_moisture(100, 0, B, 200), 0, B, 0);           /* scale > 100 % */
    assert_rgb(led_color_moisture(100, 30, 0, G), 0, 0, 0);            /* brightness 0 */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_full_is_green);
    RUN_TEST(test_midpoint_is_yellow);
    RUN_TEST(test_at_and_below_critical_is_red);
    RUN_TEST(test_just_above_critical_is_almost_red);
    RUN_TEST(test_green_rises_and_red_falls_with_moisture);
    RUN_TEST(test_out_of_range_inputs);
    return UNITY_END();
}
