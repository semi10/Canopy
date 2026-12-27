/*
 * PC tests for gesture.c: the button gesture detector (FW ADR-004, task 1.6).
 * A script of press/release steps is played at the 10 ms poll rate; every
 * gesture is recorded with the time it was reported.
 */
#include <stdio.h>
#include <string.h>

#include "gesture.h"
#include "unity.h"

#define POLL 10
#define MAX_EVENTS 16

typedef struct {
    gesture_t g;
    uint32_t at;
} event_t;

static gesture_detector_t det;
static uint32_t now;
static event_t events[MAX_EVENTS];
static int n_events;
static bool swallow; /* the pump is running */

static void start_at(uint32_t t)
{
    now = t;
    n_events = 0;
    swallow = false;
    gesture_init(&det, now);
}

void setUp(void) { start_at(1000); }
void tearDown(void) {}

/* Hold the pin at `pressed` for `ms`, polling every 10 ms. */
static void hold_pin(bool pressed, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += POLL) {
        now += POLL;
        gesture_t g = gesture_update(&det, pressed, now, swallow);
        if (g != GESTURE_NONE) {
            TEST_ASSERT_LESS_THAN_INT_MESSAGE(MAX_EVENTS, n_events, "too many events");
            events[n_events++] = (event_t){ g, now };
        }
    }
}

static void press(uint32_t ms)   { hold_pin(true, ms); }
static void release(uint32_t ms) { hold_pin(false, ms); }

static void expect_events(int n)
{
    char msg[96];
    snprintf(msg, sizeof(msg), "expected %d gesture(s), got %d (first: %s)", n, n_events,
             n_events > 0 ? gesture_name(events[0].g) : "-");
    TEST_ASSERT_EQUAL_INT_MESSAGE(n, n_events, msg);
}

/* ---- short press ---- */

static void test_short_press_reported_after_the_pause(void)
{
    press(100);
    uint32_t released = now;
    release(GESTURE_MULTI_GAP_MS - 50);
    expect_events(0); /* still waiting: could become a triple */
    release(500);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[0].g);
    /* Debounce (30 ms) plus the 400 ms window after the debounced release. */
    TEST_ASSERT_UINT32_WITHIN(POLL, released + GESTURE_DEBOUNCE_MS + GESTURE_MULTI_GAP_MS,
                              events[0].at);
}

static void test_long_press_under_2s_is_short(void)
{
    press(GESTURE_HOLD_MS - 100);
    release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[0].g);
}

static void test_two_slow_presses_are_two_shorts(void)
{
    press(100);
    release(GESTURE_MULTI_GAP_MS + 100);
    press(100);
    release(1000);
    expect_events(2);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[0].g);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[1].g);
}

/* ---- debounce ---- */

static void test_bounce_shorter_than_debounce_is_ignored(void)
{
    for (int i = 0; i < 5; i++) {
        press(GESTURE_DEBOUNCE_MS - POLL);
        release(GESTURE_DEBOUNCE_MS - POLL);
    }
    release(1000);
    expect_events(0);
}

static void test_bouncy_press_counts_once(void)
{
    /* Contact bounce at both edges around one real 150 ms press. */
    press(10); release(10); press(10); release(10);
    press(150);
    release(10); press(10);
    release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[0].g);
}

/* ---- double and triple ---- */

static void test_double_press_does_nothing(void)
{
    press(100); release(200);
    press(100); release(1000);
    expect_events(0);
}

static void test_triple_press_reported_on_third_press(void)
{
    press(100); release(200);
    press(100); release(200);
    uint32_t third = now;
    press(100);
    expect_events(1); /* already, while the third press is still down */
    TEST_ASSERT_EQUAL(GESTURE_TRIPLE, events[0].g);
    TEST_ASSERT_UINT32_WITHIN(POLL, third + GESTURE_DEBOUNCE_MS, events[0].at);
    release(1000);
    expect_events(1); /* no short press afterwards */
}

static void test_four_or_more_presses_give_one_triple(void)
{
    for (int i = 0; i < 6; i++) {
        press(100);
        release(200);
    }
    release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_TRIPLE, events[0].g);
}

static void test_hold_after_triple_is_ignored_then_detection_resumes(void)
{
    press(100); release(200);
    press(100); release(200);
    press(100); release(200);
    press(GESTURE_HOLD_MS + 500); /* still part of the swallowed run */
    release(GESTURE_MULTI_GAP_MS + 100);
    expect_events(1);
    press(100); /* after the pause: a fresh sequence */
    release(1000);
    expect_events(2);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[1].g);
}

static void test_gap_too_long_breaks_the_triple(void)
{
    press(100); release(200);
    press(100); release(GESTURE_MULTI_GAP_MS + 100); /* double: dropped */
    press(100); release(1000);                       /* new sequence: short */
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[0].g);
}

/* ---- hold ---- */

static void test_hold_reported_while_held(void)
{
    uint32_t pressed_at = now;
    press(GESTURE_HOLD_MS + 300);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_HOLD, events[0].g);
    TEST_ASSERT_UINT32_WITHIN(POLL, pressed_at + GESTURE_DEBOUNCE_MS + GESTURE_HOLD_MS + POLL,
                              events[0].at);
    release(1000);
    expect_events(1); /* nothing on release */
}

static void test_very_long_hold_reports_once(void)
{
    press(10000);
    release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_HOLD, events[0].g);
}

static void test_short_then_hold_is_only_a_hold(void)
{
    press(100); release(200);
    press(GESTURE_HOLD_MS + 100);
    release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_HOLD, events[0].g);
}

static void test_press_after_hold_starts_fresh(void)
{
    press(GESTURE_HOLD_MS + 100);
    release(200); /* within the gap, but the hold ended the sequence */
    press(100);
    release(200);
    press(100);
    release(1000);
    expect_events(1); /* hold, then a double: nothing */
    TEST_ASSERT_EQUAL(GESTURE_HOLD, events[0].g);
}

/* ---- clock ---- */

static void test_clock_wrap(void)
{
    start_at(UINT32_MAX - 150); /* the 32-bit ms clock wraps during the gestures */
    press(100); release(200);
    press(100); release(200);
    press(100); release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_TRIPLE, events[0].g);

    start_at(UINT32_MAX - 500);
    press(GESTURE_HOLD_MS + 100);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_HOLD, events[0].g);
}

static void test_idle_reports_nothing(void)
{
    release(60000);
    expect_events(0);
}

/* ---- a press while the pump runs (System ADR-011, rule 2) ---- */

static void test_press_while_pumping_is_reported_at_once(void)
{
    swallow = true;
    press(GESTURE_HOLD_MS + 500); /* held past 2 s: still no hold */
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_PRESS, events[0].g);
    TEST_ASSERT_EQUAL_UINT32(1000 + POLL + GESTURE_DEBOUNCE_MS, events[0].at); /* no 400 ms wait */
    swallow = false; /* the pump has stopped */
    release(1000);
    expect_events(1); /* no short press on release */
}

static void test_stop_press_is_no_part_of_a_triple(void)
{
    press(100); release(100);
    press(100); release(100);
    swallow = true;
    press(100);
    swallow = false;
    release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_PRESS, events[0].g);
}

static void test_presses_right_after_a_stop_are_ignored(void)
{
    swallow = true;
    press(100);
    swallow = false;
    release(100);
    press(100); release(100); /* within 400 ms: ignored, like after a triple */
    press(100); release(1000);
    expect_events(1);
    press(100); release(1000); /* after a pause: a normal short press */
    expect_events(2);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[1].g);
}

static void test_swallow_counts_only_when_a_press_starts(void)
{
    swallow = true;
    release(500); /* released all along: nothing */
    expect_events(0);
    press(100); /* starts while swallowing */
    swallow = false;
    release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_PRESS, events[0].g);

    start_at(1000);
    press(100); /* starts normally */
    swallow = true; /* the pump starts meanwhile: this press is still a short press */
    release(1000);
    expect_events(1);
    TEST_ASSERT_EQUAL(GESTURE_SHORT, events[0].g);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_short_press_reported_after_the_pause);
    RUN_TEST(test_long_press_under_2s_is_short);
    RUN_TEST(test_two_slow_presses_are_two_shorts);
    RUN_TEST(test_bounce_shorter_than_debounce_is_ignored);
    RUN_TEST(test_bouncy_press_counts_once);
    RUN_TEST(test_double_press_does_nothing);
    RUN_TEST(test_triple_press_reported_on_third_press);
    RUN_TEST(test_four_or_more_presses_give_one_triple);
    RUN_TEST(test_hold_after_triple_is_ignored_then_detection_resumes);
    RUN_TEST(test_gap_too_long_breaks_the_triple);
    RUN_TEST(test_hold_reported_while_held);
    RUN_TEST(test_very_long_hold_reports_once);
    RUN_TEST(test_short_then_hold_is_only_a_hold);
    RUN_TEST(test_press_after_hold_starts_fresh);
    RUN_TEST(test_clock_wrap);
    RUN_TEST(test_idle_reports_nothing);
    RUN_TEST(test_press_while_pumping_is_reported_at_once);
    RUN_TEST(test_stop_press_is_no_part_of_a_triple);
    RUN_TEST(test_presses_right_after_a_stop_are_ignored);
    RUN_TEST(test_swallow_counts_only_when_a_press_starts);
    return UNITY_END();
}
