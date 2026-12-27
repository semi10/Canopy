/* PC tests for the watering cycle (components/watering/watering.c, System ADR-007, ADR-011). */
#include <string.h>

#include "settings_rules.h"
#include "unity.h"
#include "watering.h"

#define MIN_MS (60ull * 1000)
#define HOUR_MS (60 * MIN_MS)
#define DAY_MS (24 * HOUR_MS)
#define CLOCK0 1800000000u /* some clock time, 2027 */

static watering_t w;
static settings_t s;
static watering_out_t out;
static watering_now_t now;

void tearDown(void) {}

/* Ready for automatic watering: 200 ml at 10 ml/s (20 s), critical 55 %, soak 15 min, 1 a day. */
void setUp(void)
{
    settings_defaults(&s);
    s.v[SETTING_AUTO_ON] = 1;
    s.v[SETTING_AMOUNT_ML] = 200;
    s.v[SETTING_CAL_DRY_MV] = 1800;
    s.v[SETTING_CAL_WET_MV] = 1645;
    TEST_ASSERT_EQUAL(SETTINGS_OK, settings_check(&s, NULL));
    now = (watering_now_t){.up_ms = 1000, .clock_s = 0};
    watering_saved_t none = {0};
    watering_init(&w, &none, &now, &s, &out);
}

static void at(uint64_t up_ms)
{
    if (now.clock_s != 0) {
        now.clock_s += (uint32_t)((up_ms - now.up_ms) / 1000);
    }
    now.up_ms = up_ms;
}

static void send(watering_event_t ev)
{
    watering_handle(&w, &ev, &now, &s, &out);
}

static void hourly(uint8_t pct)
{
    send((watering_event_t){.type = WATERING_EV_HOURLY, .reading = {.valid = true, .pct = pct}});
}

static void check(uint8_t pct)
{
    send((watering_event_t){.type = WATERING_EV_CHECK, .reading = {.valid = true, .pct = pct}});
}

static void pump_ended(watering_pump_end_t end)
{
    send((watering_event_t){.type = WATERING_EV_PUMP_ENDED, .pump_end = end});
}

static void cmd(watering_ev_type_t type, watering_by_t by)
{
    send((watering_event_t){.type = type, .by = by});
}

static bool logged(watering_log_type_t t)
{
    for (int i = 0; i < out.n_log; i++) {
        if (out.log[i].type == t) {
            return true;
        }
    }
    return false;
}

static watering_by_t logged_by(watering_log_type_t t)
{
    for (int i = 0; i < out.n_log; i++) {
        if (out.log[i].type == t) {
            return out.log[i].by;
        }
    }
    TEST_FAIL_MESSAGE("not logged");
    return WATERING_BY_OTHER;
}

static watering_saved_t saved(void)
{
    watering_saved_t sv;
    watering_get_saved(&w, &sv);
    return sv;
}

/* An automatic run at the hourly reading, ended on time: the soak starts. */
static void auto_run_done(void)
{
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_TRIGGERED));
    TEST_ASSERT_EQUAL_UINT32(20000, out.pump_start_ms);
    at(now.up_ms + 20000);
    pump_ended(WATERING_PUMP_TIME_UP);
    TEST_ASSERT_TRUE(out.check_set);
}

/* ---- the hourly decision ---- */

static void test_nothing_saved_starts_quiet(void)
{
    watering_saved_t none = {0};
    watering_init(&w, &none, &now, &s, &out);
    TEST_ASSERT_FALSE(out.save);
    TEST_ASSERT_FALSE(out.check_set);
    TEST_ASSERT_EQUAL(0, watering_blockers(&w, &now, &s, false));
}

static void test_above_critical_needs_no_watering(void)
{
    hourly(56);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_NOT_NEEDED));
    TEST_ASSERT_EQUAL_UINT32(0, out.pump_start_ms);
    TEST_ASSERT_FALSE(out.save);
}

static void test_at_critical_waters_and_stores_the_run_first(void)
{
    hourly(55);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_TRIGGERED));
    TEST_ASSERT_EQUAL_UINT32(20000, out.pump_start_ms);
    TEST_ASSERT_TRUE(out.save); /* the app saves before it starts the pump */
    watering_saved_t sv = saved();
    TEST_ASSERT_TRUE(sv.check_due);
    TEST_ASSERT_EQUAL_UINT32(WATERING_RUN_BEFORE_CLOCK, sv.run[0]);
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now));
}

static void test_run_stores_the_clock_time_when_set(void)
{
    now.clock_s = CLOCK0;
    hourly(40);
    TEST_ASSERT_EQUAL_UINT32(CLOCK0, saved().run[0]);
}

static void test_no_valid_reading_never_waters(void)
{
    send((watering_event_t){.type = WATERING_EV_HOURLY, .reading = {.valid = false}});
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_BLOCKED));
    TEST_ASSERT_EQUAL_UINT32(0, out.pump_start_ms);
}

static void expect_blocked(uint32_t bit)
{
    TEST_ASSERT_BITS(bit, bit, watering_blockers(&w, &now, &s, false));
    hourly(10);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_BLOCKED));
    TEST_ASSERT_EQUAL_UINT32(0, out.pump_start_ms);
    TEST_ASSERT_FALSE(logged(WATERING_LOG_WARNING_RAISED));
}

static void test_switch_off_blocks(void)
{
    s.v[SETTING_AUTO_ON] = 0;
    expect_blocked(WATERING_BLOCK_OFF);
}

static void test_no_amount_blocks(void)
{
    s.v[SETTING_AMOUNT_ML] = SETTINGS_UNSET;
    expect_blocked(WATERING_BLOCK_NO_AMOUNT);
}

static void test_missing_calibration_blocks(void)
{
    s.v[SETTING_CAL_DRY_MV] = SETTINGS_UNSET;
    expect_blocked(WATERING_BLOCK_NOT_CALIBRATED);
}

static void test_blockers_report_every_reason(void)
{
    settings_defaults(&s);
    uint32_t b = watering_blockers(&w, &now, &s, false);
    TEST_ASSERT_EQUAL_HEX32(WATERING_BLOCK_OFF | WATERING_BLOCK_NO_AMOUNT |
                                WATERING_BLOCK_NOT_CALIBRATED,
                            b);
    setUp();
    TEST_ASSERT_EQUAL_HEX32(WATERING_BLOCK_OUT_OF_RANGE, watering_blockers(&w, &now, &s, true));
    hourly(50);
    TEST_ASSERT_EQUAL_HEX32(WATERING_BLOCK_DAILY_LIMIT | WATERING_BLOCK_BUSY,
                            watering_blockers(&w, &now, &s, false));
}

static void test_no_second_run_while_one_is_due_a_check(void)
{
    auto_run_done();
    s.v[SETTING_PER_DAY] = 4;
    at(now.up_ms + 10 * MIN_MS); /* still soaking */
    hourly(10);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_BLOCKED));
    TEST_ASSERT_EQUAL_UINT32(0, out.pump_start_ms);
}

/* ---- the check ---- */

static void test_check_is_one_soak_delay_after_the_run(void)
{
    hourly(50);
    at(now.up_ms + 20000);
    pump_ended(WATERING_PUMP_TIME_UP);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_AUTO_DONE));
    TEST_ASSERT_TRUE(out.check_set);
    TEST_ASSERT_EQUAL_UINT64(now.up_ms + 15 * MIN_MS, out.check_at_ms);
}

static void test_check_above_critical_is_ok(void)
{
    auto_run_done();
    at(now.up_ms + 15 * MIN_MS);
    check(70);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_CHECK_OK));
    TEST_ASSERT_TRUE(out.save);
    TEST_ASSERT_FALSE(saved().check_due);
    TEST_ASSERT_FALSE(saved().fault);
}

static void test_check_at_critical_raises_the_fault(void)
{
    auto_run_done();
    check(55);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_CHECK_FAILED));
    TEST_ASSERT_TRUE(saved().fault);
    TEST_ASSERT_FALSE(saved().check_due);
}

static void test_rule9_check_without_valid_reading_raises_the_fault(void)
{
    auto_run_done();
    send((watering_event_t){.type = WATERING_EV_CHECK, .reading = {.valid = false}});
    TEST_ASSERT_TRUE(logged(WATERING_LOG_CHECK_FAILED));
    TEST_ASSERT_TRUE(saved().fault);
}

static void test_rule7_check_uses_the_critical_level_at_check_time(void)
{
    auto_run_done();
    s.v[SETTING_CRIT_PCT] = 40;
    check(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_CHECK_OK));
}

static void test_rule7_switch_off_keeps_the_check(void)
{
    auto_run_done();
    s.v[SETTING_AUTO_ON] = 0;
    check(30);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_CHECK_FAILED));
    TEST_ASSERT_TRUE(saved().fault);
}

static void test_stale_check_is_ignored(void)
{
    check(10); /* nothing due */
    TEST_ASSERT_EQUAL(0, out.n_log);
    hourly(50); /* run going: check due, but its timer is not set yet */
    check(10);
    TEST_ASSERT_EQUAL(0, out.n_log);
    TEST_ASSERT_FALSE(w.fault);
}

static void test_guard_stop_is_a_normal_end_late(void)
{
    hourly(50);
    at(now.up_ms + 21000);
    pump_ended(WATERING_PUMP_GUARD);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_GUARD_STOP));
    TEST_ASSERT_TRUE(logged(WATERING_LOG_AUTO_DONE));
    TEST_ASSERT_TRUE(out.check_set);
}

static void test_pump_refusing_to_start_counts_but_has_no_check(void)
{
    hourly(50);
    pump_ended(WATERING_PUMP_FAILED);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_PUMP_FAILED));
    TEST_ASSERT_FALSE(out.check_set);
    TEST_ASSERT_FALSE(saved().check_due);
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now));
}

/* ---- the fault ---- */

static void fault_raised(void)
{
    auto_run_done();
    check(30);
    TEST_ASSERT_TRUE(w.fault);
}

static void test_fault_blocks_automatic_watering(void)
{
    fault_raised();
    s.v[SETTING_PER_DAY] = 4;
    expect_blocked(WATERING_BLOCK_FAULT);
}

static void test_manual_watering_allowed_during_a_fault(void)
{
    fault_raised();
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_BUTTON);
    TEST_ASSERT_EQUAL(WATERING_OK, out.refused);
    TEST_ASSERT_EQUAL_UINT32(20000, out.pump_start_ms);
    TEST_ASSERT_TRUE(w.fault); /* stays raised */
}

static void test_ack_without_fault_is_refused(void)
{
    cmd(WATERING_EV_ACK, WATERING_BY_BUTTON);
    TEST_ASSERT_EQUAL(WATERING_REFUSED_NO_FAULT, out.refused);
    TEST_ASSERT_FALSE(out.save);
}

static void test_ack_clears_the_fault(void)
{
    fault_raised();
    cmd(WATERING_EV_ACK, WATERING_BY_HOST);
    TEST_ASSERT_EQUAL(WATERING_OK, out.refused);
    TEST_ASSERT_EQUAL(WATERING_BY_HOST, logged_by(WATERING_LOG_FAULT_ACK));
    TEST_ASSERT_TRUE(out.save);
    TEST_ASSERT_FALSE(saved().fault);
}

static void test_rule6_ack_while_dry_resumes_when_the_limit_allows(void)
{
    uint64_t run_at = now.up_ms;
    fault_raised();
    at(now.up_ms + HOUR_MS);
    cmd(WATERING_EV_ACK, WATERING_BY_BUTTON);
    at(now.up_ms + HOUR_MS);
    hourly(30); /* the failed run still counts: 1 a day is used up */
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_LIMITED));
    TEST_ASSERT_EQUAL_UINT32(0, out.pump_start_ms);
    at(run_at + DAY_MS);
    hourly(30);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_TRIGGERED));
}

/* ---- the daily limit (rolling 24 h) and its warning ---- */

static void ok_run_then_dry_again(void)
{
    auto_run_done();
    check(80);
    at(now.up_ms + 2 * HOUR_MS);
    hourly(50);
}

static void test_limit_raises_the_warning_once(void)
{
    ok_run_then_dry_again();
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_LIMITED));
    TEST_ASSERT_TRUE(logged(WATERING_LOG_WARNING_RAISED));
    TEST_ASSERT_TRUE(out.save);
    TEST_ASSERT_TRUE(saved().warning);
    TEST_ASSERT_EQUAL_UINT32(0, out.pump_start_ms);
    at(now.up_ms + HOUR_MS);
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_LIMITED));
    TEST_ASSERT_FALSE(logged(WATERING_LOG_WARNING_RAISED));
    TEST_ASSERT_FALSE(out.save);
}

static void test_warning_does_not_block(void)
{
    ok_run_then_dry_again();
    TEST_ASSERT_TRUE(w.warning);
    TEST_ASSERT_BITS_LOW(WATERING_BLOCK_FAULT, watering_blockers(&w, &now, &s, false));
    s.v[SETTING_PER_DAY] = 2; /* more allowed: waters despite the warning */
    at(now.up_ms + HOUR_MS);
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_TRIGGERED));
}

static void test_rule8_warning_clears_at_the_next_passing_check(void)
{
    uint64_t run_at = now.up_ms;
    ok_run_then_dry_again();
    at(run_at + DAY_MS);
    auto_run_done();
    TEST_ASSERT_TRUE(w.warning); /* not yet: only when the check passes */
    check(80);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_WARNING_CLEARED));
    TEST_ASSERT_FALSE(saved().warning);
}

static void test_rule8_warning_stays_when_the_check_fails(void)
{
    uint64_t run_at = now.up_ms;
    ok_run_then_dry_again();
    at(run_at + DAY_MS);
    auto_run_done();
    check(20);
    TEST_ASSERT_TRUE(w.warning);
    TEST_ASSERT_TRUE(w.fault);
    cmd(WATERING_EV_ACK, WATERING_BY_BUTTON); /* the acknowledgement clears both */
    TEST_ASSERT_TRUE(logged(WATERING_LOG_WARNING_CLEARED));
    TEST_ASSERT_FALSE(saved().warning);
    TEST_ASSERT_FALSE(saved().fault);
}

static void test_rolling_day_edge(void)
{
    uint64_t run_at = now.up_ms;
    auto_run_done();
    check(80);
    at(run_at + DAY_MS - 1);
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_LIMITED));
    at(run_at + DAY_MS);
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_TRIGGERED));
}

static void test_runs_per_day_up_to_four(void)
{
    s.v[SETTING_PER_DAY] = 4;
    for (int i = 0; i < 4; i++) {
        auto_run_done();
        check(80);
        at(now.up_ms + HOUR_MS);
    }
    TEST_ASSERT_EQUAL(4, watering_runs_24h(&w, &now));
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_LIMITED));
    s.v[SETTING_PER_DAY] = 2; /* lowered: still limited */
    at(now.up_ms + HOUR_MS);
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_LIMITED));
}

static void test_manual_runs_do_not_count(void)
{
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_HOST);
    pump_ended(WATERING_PUMP_TIME_UP);
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_BUTTON);
    pump_ended(WATERING_PUMP_TIME_UP);
    TEST_ASSERT_EQUAL(0, watering_runs_24h(&w, &now));
    at(now.up_ms + HOUR_MS);
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_TRIGGERED));
}

/* ---- manual watering and stops ---- */

static void test_manual_needs_the_amount(void)
{
    s.v[SETTING_AMOUNT_ML] = SETTINGS_UNSET;
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_BUTTON);
    TEST_ASSERT_EQUAL(WATERING_REFUSED_NO_AMOUNT, out.refused);
    TEST_ASSERT_EQUAL_UINT32(0, out.pump_start_ms);
}

static void test_rule4_manual_run_has_no_check(void)
{
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_CONSOLE);
    TEST_ASSERT_EQUAL(WATERING_BY_CONSOLE, logged_by(WATERING_LOG_MANUAL_START));
    TEST_ASSERT_FALSE(out.save);
    pump_ended(WATERING_PUMP_TIME_UP);
    TEST_ASSERT_EQUAL(WATERING_BY_C6, logged_by(WATERING_LOG_MANUAL_STOP));
    TEST_ASSERT_FALSE(out.check_set);
    TEST_ASSERT_FALSE(w.check_due);
}

static void test_rule5_start_while_running_is_refused(void)
{
    hourly(50);
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_HOST);
    TEST_ASSERT_EQUAL(WATERING_REFUSED_BUSY, out.refused);
    TEST_ASSERT_EQUAL_UINT32(0, out.pump_start_ms);
    pump_ended(WATERING_PUMP_TIME_UP);
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_HOST);
    TEST_ASSERT_EQUAL(WATERING_OK, out.refused);
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_BUTTON);
    TEST_ASSERT_EQUAL(WATERING_REFUSED_BUSY, out.refused);
}

static void test_rule5_stop_stops_any_run(void)
{
    cmd(WATERING_EV_STOP, WATERING_BY_HOST);
    TEST_ASSERT_EQUAL(WATERING_REFUSED_NOT_RUNNING, out.refused);
    TEST_ASSERT_FALSE(out.pump_stop);
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_BUTTON);
    cmd(WATERING_EV_STOP, WATERING_BY_HOST);
    TEST_ASSERT_TRUE(out.pump_stop);
    pump_ended(WATERING_PUMP_STOPPED);
    TEST_ASSERT_EQUAL(WATERING_BY_HOST, logged_by(WATERING_LOG_MANUAL_STOP));
}

static void test_rule3_automatic_run_stopped_early(void)
{
    hourly(50);
    at(now.up_ms + 5000);
    cmd(WATERING_EV_STOP, WATERING_BY_BUTTON);
    TEST_ASSERT_TRUE(out.pump_stop);
    pump_ended(WATERING_PUMP_STOPPED);
    TEST_ASSERT_EQUAL(WATERING_BY_BUTTON, logged_by(WATERING_LOG_AUTO_STOPPED));
    TEST_ASSERT_FALSE(out.check_set);
    TEST_ASSERT_TRUE(out.save);
    TEST_ASSERT_FALSE(saved().check_due);
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now)); /* still counts */
    at(now.up_ms + HOUR_MS);
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_LIMITED));
    TEST_ASSERT_FALSE(w.fault);
}

static void test_first_stop_request_names_who_stopped(void)
{
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_HOST);
    cmd(WATERING_EV_STOP, WATERING_BY_BUTTON);
    cmd(WATERING_EV_STOP, WATERING_BY_HOST);
    TEST_ASSERT_TRUE(out.pump_stop);
    pump_ended(WATERING_PUMP_STOPPED);
    TEST_ASSERT_EQUAL(WATERING_BY_BUTTON, logged_by(WATERING_LOG_MANUAL_STOP));
}

static void test_raw_pump_stop_during_auto_run_is_by_other(void)
{
    hourly(50);
    pump_ended(WATERING_PUMP_STOPPED); /* `pump stop` on the console, no stop request */
    TEST_ASSERT_EQUAL(WATERING_BY_OTHER, logged_by(WATERING_LOG_AUTO_STOPPED));
}

static void test_raw_pump_run_while_idle_is_ignored(void)
{
    pump_ended(WATERING_PUMP_TIME_UP);
    TEST_ASSERT_EQUAL(0, out.n_log);
    TEST_ASSERT_FALSE(out.check_set);
}

static void test_rule1_manual_during_soak_keeps_the_check(void)
{
    auto_run_done();
    uint64_t check_at = w.check_at_ms;
    at(now.up_ms + 5 * MIN_MS);
    cmd(WATERING_EV_MANUAL_START, WATERING_BY_BUTTON);
    TEST_ASSERT_EQUAL(WATERING_OK, out.refused);
    TEST_ASSERT_FALSE(out.check_cancel);
    pump_ended(WATERING_PUMP_TIME_UP);
    TEST_ASSERT_FALSE(out.check_set);
    TEST_ASSERT_EQUAL_UINT64(check_at, w.check_at_ms);
    at(check_at);
    check(30); /* the tank was empty: the manual run did not help either */
    TEST_ASSERT_TRUE(logged(WATERING_LOG_CHECK_FAILED));
}

/* ---- across a reboot ---- */

static void reboot(watering_saved_t sv)
{
    now.up_ms = 500;
    watering_init(&w, &sv, &now, &s, &out);
}

static void test_state_survives_a_reboot(void)
{
    ok_run_then_dry_again(); /* one run, the warning raised */
    s.v[SETTING_PER_DAY] = 2;
    at(now.up_ms + HOUR_MS);
    fault_raised(); /* a second run, whose check fails */
    watering_saved_t sv = saved();
    TEST_ASSERT_TRUE(sv.fault && sv.warning);
    TEST_ASSERT_EQUAL(2, watering_runs_24h(&w, &now));
    reboot(sv);
    TEST_ASSERT_TRUE(w.fault);
    TEST_ASSERT_TRUE(w.warning);
    watering_saved_t again;
    watering_get_saved(&w, &again);
    TEST_ASSERT_EQUAL_MEMORY(&sv, &again, sizeof sv);
}

static void test_check_due_at_boot_is_one_soak_delay_after_boot(void)
{
    auto_run_done();
    reboot(saved());
    TEST_ASSERT_TRUE(out.check_set);
    TEST_ASSERT_EQUAL_UINT64(500 + 15 * MIN_MS, out.check_at_ms);
    at(out.check_at_ms);
    check(30);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_CHECK_FAILED));
}

static void test_reset_during_an_automatic_run_still_checks(void)
{
    hourly(50); /* the pump runs; the C6 resets */
    reboot(saved());
    TEST_ASSERT_TRUE(out.check_set);
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now));
}

/* Phase 3 review: NVS can drop the state without an error, so its loss raises the fault. */
static void test_lost_state_raises_the_fault(void)
{
    watering_saved_t sv = {.lost = true};
    reboot(sv);
    TEST_ASSERT_TRUE(w.fault);
    TEST_ASSERT_TRUE(out.save);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_STATE_LOST));
    TEST_ASSERT_TRUE(saved().fault);
    at(now.up_ms + HOUR_MS);
    hourly(30);
    TEST_ASSERT_EQUAL(0, out.pump_start_ms); /* blocked until acknowledged */
    cmd(WATERING_EV_ACK, WATERING_BY_BUTTON);
    at(now.up_ms + HOUR_MS);
    hourly(30);
    TEST_ASSERT_NOT_EQUAL(0, out.pump_start_ms);
}

static void test_state_kept_is_not_lost(void)
{
    reboot(saved());
    TEST_ASSERT_FALSE(w.fault);
    TEST_ASSERT_FALSE(logged(WATERING_LOG_STATE_LOST));
}

static void test_stored_run_counts_from_boot_until_the_clock_is_set(void)
{
    now.clock_s = CLOCK0;
    hourly(50); /* stored with its clock time */
    pump_ended(WATERING_PUMP_STOPPED);
    watering_saved_t sv = saved();
    now.clock_s = 0;
    reboot(sv);
    at(now.up_ms + HOUR_MS);
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_LIMITED));
    /* The Host sets the clock: the run was 30 h ago, so the limit is free. */
    now.clock_s = CLOCK0 + 30 * 3600;
    cmd(WATERING_EV_CLOCK_SET, WATERING_BY_HOST);
    TEST_ASSERT_TRUE(out.save); /* the old run is freed */
    TEST_ASSERT_EQUAL(0, watering_runs_24h(&w, &now));
    hourly(50);
    TEST_ASSERT_TRUE(logged(WATERING_LOG_SAMPLE_TRIGGERED));
}

static void test_stored_run_by_clock_keeps_counting_when_recent(void)
{
    now.clock_s = CLOCK0;
    hourly(50);
    pump_ended(WATERING_PUMP_STOPPED);
    watering_saved_t sv = saved();
    now.clock_s = 0;
    reboot(sv);
    now.clock_s = CLOCK0 + 3 * 3600; /* 3 h later: 21 h to go */
    cmd(WATERING_EV_CLOCK_SET, WATERING_BY_HOST);
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now));
    at(now.up_ms + 21 * HOUR_MS - 1000);
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now));
    at(now.up_ms + 1000);
    TEST_ASSERT_EQUAL(0, watering_runs_24h(&w, &now));
}

static void test_run_before_the_clock_counts_from_boot_after_a_reboot(void)
{
    hourly(50); /* clock never set */
    pump_ended(WATERING_PUMP_STOPPED);
    reboot(saved());
    now.clock_s = CLOCK0;
    cmd(WATERING_EV_CLOCK_SET, WATERING_BY_HOST);
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now)); /* its real age is unknown */
    at(DAY_MS - 1); /* counted from boot (uptime 0) */
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now));
    at(DAY_MS);
    TEST_ASSERT_EQUAL(0, watering_runs_24h(&w, &now));
}

static void test_run_of_this_boot_gets_its_clock_time_when_set(void)
{
    hourly(50);
    pump_ended(WATERING_PUMP_STOPPED);
    TEST_ASSERT_EQUAL_UINT32(WATERING_RUN_BEFORE_CLOCK, saved().run[0]);
    at(now.up_ms + 2 * HOUR_MS);
    now.clock_s = CLOCK0;
    cmd(WATERING_EV_CLOCK_SET, WATERING_BY_HOST);
    TEST_ASSERT_TRUE(out.save);
    TEST_ASSERT_EQUAL_UINT32(CLOCK0 - 2 * 3600, saved().run[0]);
    /* After a reboot it counts by that clock time. */
    watering_saved_t sv = saved();
    now.clock_s = 0;
    reboot(sv);
    now.clock_s = CLOCK0 + 22 * 3600; /* the run is 24 h old */
    cmd(WATERING_EV_CLOCK_SET, WATERING_BY_HOST);
    TEST_ASSERT_EQUAL(0, watering_runs_24h(&w, &now));
}

static void test_run_with_a_future_clock_time_counts_as_now(void)
{
    watering_saved_t sv = {.run = {CLOCK0 + 3600}};
    now.clock_s = CLOCK0;
    reboot(sv);
    TEST_ASSERT_EQUAL(1, watering_runs_24h(&w, &now));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nothing_saved_starts_quiet);
    RUN_TEST(test_above_critical_needs_no_watering);
    RUN_TEST(test_at_critical_waters_and_stores_the_run_first);
    RUN_TEST(test_run_stores_the_clock_time_when_set);
    RUN_TEST(test_no_valid_reading_never_waters);
    RUN_TEST(test_switch_off_blocks);
    RUN_TEST(test_no_amount_blocks);
    RUN_TEST(test_missing_calibration_blocks);
    RUN_TEST(test_blockers_report_every_reason);
    RUN_TEST(test_no_second_run_while_one_is_due_a_check);
    RUN_TEST(test_check_is_one_soak_delay_after_the_run);
    RUN_TEST(test_check_above_critical_is_ok);
    RUN_TEST(test_check_at_critical_raises_the_fault);
    RUN_TEST(test_rule9_check_without_valid_reading_raises_the_fault);
    RUN_TEST(test_rule7_check_uses_the_critical_level_at_check_time);
    RUN_TEST(test_rule7_switch_off_keeps_the_check);
    RUN_TEST(test_stale_check_is_ignored);
    RUN_TEST(test_guard_stop_is_a_normal_end_late);
    RUN_TEST(test_pump_refusing_to_start_counts_but_has_no_check);
    RUN_TEST(test_fault_blocks_automatic_watering);
    RUN_TEST(test_manual_watering_allowed_during_a_fault);
    RUN_TEST(test_ack_without_fault_is_refused);
    RUN_TEST(test_ack_clears_the_fault);
    RUN_TEST(test_rule6_ack_while_dry_resumes_when_the_limit_allows);
    RUN_TEST(test_limit_raises_the_warning_once);
    RUN_TEST(test_warning_does_not_block);
    RUN_TEST(test_rule8_warning_clears_at_the_next_passing_check);
    RUN_TEST(test_rule8_warning_stays_when_the_check_fails);
    RUN_TEST(test_rolling_day_edge);
    RUN_TEST(test_runs_per_day_up_to_four);
    RUN_TEST(test_manual_runs_do_not_count);
    RUN_TEST(test_manual_needs_the_amount);
    RUN_TEST(test_rule4_manual_run_has_no_check);
    RUN_TEST(test_rule5_start_while_running_is_refused);
    RUN_TEST(test_rule5_stop_stops_any_run);
    RUN_TEST(test_rule3_automatic_run_stopped_early);
    RUN_TEST(test_first_stop_request_names_who_stopped);
    RUN_TEST(test_raw_pump_stop_during_auto_run_is_by_other);
    RUN_TEST(test_raw_pump_run_while_idle_is_ignored);
    RUN_TEST(test_rule1_manual_during_soak_keeps_the_check);
    RUN_TEST(test_state_survives_a_reboot);
    RUN_TEST(test_check_due_at_boot_is_one_soak_delay_after_boot);
    RUN_TEST(test_reset_during_an_automatic_run_still_checks);
    RUN_TEST(test_lost_state_raises_the_fault);
    RUN_TEST(test_state_kept_is_not_lost);
    RUN_TEST(test_stored_run_counts_from_boot_until_the_clock_is_set);
    RUN_TEST(test_stored_run_by_clock_keeps_counting_when_recent);
    RUN_TEST(test_run_before_the_clock_counts_from_boot_after_a_reboot);
    RUN_TEST(test_run_of_this_boot_gets_its_clock_time_when_set);
    RUN_TEST(test_run_with_a_future_clock_time_counts_as_now);
    return UNITY_END();
}
