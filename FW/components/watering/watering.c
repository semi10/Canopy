/*
 * The automatic watering cycle (System ADR-007, ADR-011; FW ADR-009).
 * Pure logic: see watering.h. Rule numbers refer to the edge cases of System ADR-011.
 */
#include "watering.h"

#include <string.h>

#include "moisture_cal.h"

static void add_log(watering_out_t *out, watering_log_type_t type, watering_by_t by)
{
    if (out->n_log < WATERING_MAX_LOG) {
        out->log[out->n_log++] = (watering_log_t){.type = type, .by = by};
    }
}

static bool run_used(const watering_t *w, int i)
{
    return w->run[i].clock_s != WATERING_RUN_EMPTY;
}

/*
 * How long ago run i started. A run of this boot is timed by uptime. A run from
 * an earlier boot counts from boot until the clock is set; then a run with a
 * clock time counts by its real age, and one made before the clock was set keeps
 * counting from boot (System ADR-011). A clock time in the future counts as now.
 */
static uint64_t run_age_ms(const watering_t *w, int i, const watering_now_t *now)
{
    if (w->run[i].this_boot) {
        return now->up_ms - w->run[i].up_ms;
    }
    if (now->clock_s != 0 && w->run[i].clock_s != WATERING_RUN_BEFORE_CLOCK) {
        return now->clock_s > w->run[i].clock_s
                   ? (uint64_t)(now->clock_s - w->run[i].clock_s) * 1000u
                   : 0;
    }
    return now->up_ms;
}

/* Give this boot's runs their clock time once the clock is set, and free runs older than a day. */
static void refresh(watering_t *w, const watering_now_t *now, watering_out_t *out)
{
    for (int i = 0; i < WATERING_RUN_SLOTS; i++) {
        if (!run_used(w, i)) {
            continue;
        }
        if (run_age_ms(w, i, now) >= WATERING_WINDOW_MS) {
            memset(&w->run[i], 0, sizeof w->run[i]);
            out->save = true;
            continue;
        }
        if (w->run[i].this_boot && w->run[i].clock_s == WATERING_RUN_BEFORE_CLOCK &&
            now->clock_s != 0) {
            uint64_t ago_s = (now->up_ms - w->run[i].up_ms) / 1000u;
            if (now->clock_s > ago_s + WATERING_RUN_BEFORE_CLOCK) {
                w->run[i].clock_s = (uint32_t)(now->clock_s - ago_s);
                out->save = true;
            }
        }
    }
}

uint8_t watering_runs_24h(const watering_t *w, const watering_now_t *now)
{
    uint8_t n = 0;
    for (int i = 0; i < WATERING_RUN_SLOTS; i++) {
        if (run_used(w, i) && run_age_ms(w, i, now) < WATERING_WINDOW_MS) {
            n++;
        }
    }
    return n;
}

uint32_t watering_blockers(const watering_t *w, const watering_now_t *now, const settings_t *s,
                           bool last_out_of_range)
{
    uint32_t b = 0;
    if (!s->v[SETTING_AUTO_ON]) {
        b |= WATERING_BLOCK_OFF;
    }
    if (s->v[SETTING_AMOUNT_ML] == SETTINGS_UNSET) {
        b |= WATERING_BLOCK_NO_AMOUNT;
    }
    if (!moisture_cal_pair_ok(s->v[SETTING_CAL_DRY_MV], s->v[SETTING_CAL_WET_MV])) {
        b |= WATERING_BLOCK_NOT_CALIBRATED;
    } else if (last_out_of_range) {
        b |= WATERING_BLOCK_OUT_OF_RANGE;
    }
    if (w->fault) {
        b |= WATERING_BLOCK_FAULT;
    }
    if (watering_runs_24h(w, now) >= s->v[SETTING_PER_DAY]) {
        b |= WATERING_BLOCK_DAILY_LIMIT;
    }
    if (w->pump != WATERING_PUMP_IDLE || w->check_due) {
        b |= WATERING_BLOCK_BUSY;
    }
    return b;
}

static void start_pump(watering_t *w, watering_pump_t mode, const settings_t *s,
                       watering_out_t *out)
{
    w->pump = mode;
    w->stop_requested = false;
    out->pump_start_ms = settings_run_ms(s->v[SETTING_AMOUNT_ML], s->v[SETTING_FLOW_DML]);
}

static void on_hourly(watering_t *w, const watering_event_t *ev, const watering_now_t *now,
                      const settings_t *s, watering_out_t *out)
{
    if (!ev->reading.valid) {
        add_log(out, WATERING_LOG_SAMPLE_BLOCKED, WATERING_BY_C6);
        return;
    }
    if (ev->reading.pct > s->v[SETTING_CRIT_PCT]) {
        add_log(out, WATERING_LOG_SAMPLE_NOT_NEEDED, WATERING_BY_C6);
        return;
    }
    uint32_t b = watering_blockers(w, now, s, false);
    if (b & ~WATERING_BLOCK_DAILY_LIMIT) {
        add_log(out, WATERING_LOG_SAMPLE_BLOCKED, WATERING_BY_C6);
        return;
    }
    int slot = -1;
    for (int i = 0; i < WATERING_RUN_SLOTS && slot < 0; i++) {
        if (!run_used(w, i)) {
            slot = i;
        }
    }
    if ((b & WATERING_BLOCK_DAILY_LIMIT) || slot < 0) {
        add_log(out, WATERING_LOG_SAMPLE_LIMITED, WATERING_BY_C6);
        if (!w->warning) {
            w->warning = true;
            out->save = true;
            add_log(out, WATERING_LOG_WARNING_RAISED, WATERING_BY_C6);
        }
        return;
    }
    /* Stored before the pump starts, with the check marked due, so a reset during
     * the run neither forgets the run nor skips its check (System ADR-011). */
    w->run[slot].clock_s = now->clock_s != 0 ? now->clock_s : WATERING_RUN_BEFORE_CLOCK;
    w->run[slot].this_boot = true;
    w->run[slot].up_ms = now->up_ms;
    w->check_due = true;
    out->save = true;
    start_pump(w, WATERING_PUMP_AUTO, s, out);
    add_log(out, WATERING_LOG_SAMPLE_TRIGGERED, WATERING_BY_C6);
}

static void on_check(watering_t *w, const watering_event_t *ev, const settings_t *s,
                     watering_out_t *out)
{
    /* A check only follows a finished automatic run; anything else is a stale timer. */
    if (!w->check_due || !w->check_timer || w->pump == WATERING_PUMP_AUTO) {
        return;
    }
    w->check_due = false;
    w->check_timer = false;
    out->save = true;
    /* Rule 7: the critical level in force now. Rule 9: no valid % is a fault. */
    if (ev->reading.valid && ev->reading.pct > s->v[SETTING_CRIT_PCT]) {
        add_log(out, WATERING_LOG_CHECK_OK, WATERING_BY_C6);
        if (w->warning) { /* rule 8 */
            w->warning = false;
            add_log(out, WATERING_LOG_WARNING_CLEARED, WATERING_BY_C6);
        }
    } else {
        w->fault = true;
        add_log(out, WATERING_LOG_CHECK_FAILED, WATERING_BY_C6);
    }
}

static void on_pump_ended(watering_t *w, const watering_event_t *ev, const watering_now_t *now,
                          const settings_t *s, watering_out_t *out)
{
    if (w->pump == WATERING_PUMP_IDLE) {
        return; /* a raw `pump` run: not ours */
    }
    watering_by_t by = w->stop_requested ? w->stop_by : WATERING_BY_OTHER;
    watering_pump_end_t end = ev->pump_end;
    if (end == WATERING_PUMP_GUARD) {
        add_log(out, WATERING_LOG_GUARD_STOP, WATERING_BY_C6);
    }
    if (w->pump == WATERING_PUMP_AUTO) {
        if (end == WATERING_PUMP_FAILED || end == WATERING_PUMP_STOPPED) {
            /* Rule 3: the run still counts, but no check and no fault follow. */
            w->check_due = false;
            out->save = true;
            add_log(out, end == WATERING_PUMP_FAILED ? WATERING_LOG_PUMP_FAILED
                                                     : WATERING_LOG_AUTO_STOPPED,
                    by);
        } else {
            /* Ran its time (the guard only ends it late): the soak starts. */
            w->check_timer = true;
            w->check_at_ms = now->up_ms + (uint64_t)s->v[SETTING_SOAK_MIN] * 60000u;
            out->check_set = true;
            out->check_at_ms = w->check_at_ms;
            add_log(out, WATERING_LOG_AUTO_DONE, WATERING_BY_C6);
        }
    } else if (end == WATERING_PUMP_FAILED) {
        add_log(out, WATERING_LOG_PUMP_FAILED, WATERING_BY_C6);
    } else {
        add_log(out, WATERING_LOG_MANUAL_STOP,
                end == WATERING_PUMP_STOPPED ? by : WATERING_BY_C6);
    }
    w->pump = WATERING_PUMP_IDLE;
    w->stop_requested = false;
}

static void on_manual_start(watering_t *w, const watering_event_t *ev, const settings_t *s,
                            watering_out_t *out)
{
    if (w->pump != WATERING_PUMP_IDLE) {
        out->refused = WATERING_REFUSED_BUSY; /* rule 5 */
        return;
    }
    if (s->v[SETTING_AMOUNT_ML] == SETTINGS_UNSET) {
        out->refused = WATERING_REFUSED_NO_AMOUNT;
        return;
    }
    /* Rules 1 and 4: a check still due keeps its time; this run gets no check of its own. */
    start_pump(w, WATERING_PUMP_MANUAL, s, out);
    add_log(out, WATERING_LOG_MANUAL_START, ev->by);
}

static void on_stop(watering_t *w, const watering_event_t *ev, watering_out_t *out)
{
    if (w->pump == WATERING_PUMP_IDLE) {
        out->refused = WATERING_REFUSED_NOT_RUNNING;
        return;
    }
    if (!w->stop_requested) {
        w->stop_requested = true;
        w->stop_by = ev->by;
    }
    out->pump_stop = true;
}

static void on_ack(watering_t *w, const watering_event_t *ev, watering_out_t *out)
{
    if (!w->fault) {
        out->refused = WATERING_REFUSED_NO_FAULT;
        return;
    }
    /* Rule 6: automatic watering resumes at the next hourly reading the limit allows. */
    w->fault = false;
    out->save = true;
    add_log(out, WATERING_LOG_FAULT_ACK, ev->by);
    if (w->warning) { /* rule 8 */
        w->warning = false;
        add_log(out, WATERING_LOG_WARNING_CLEARED, WATERING_BY_C6);
    }
}

void watering_init(watering_t *w, const watering_saved_t *saved, const watering_now_t *now,
                   const settings_t *s, watering_out_t *out)
{
    memset(w, 0, sizeof *w);
    memset(out, 0, sizeof *out);
    w->fault = saved->fault;
    w->warning = saved->warning;
    w->check_due = saved->check_due;
    for (int i = 0; i < WATERING_RUN_SLOTS; i++) {
        w->run[i].clock_s = saved->run[i];
    }
    if (saved->lost) {
        w->fault = true;
        out->save = true;
        add_log(out, WATERING_LOG_STATE_LOST, WATERING_BY_C6);
    }
    if (w->check_due) {
        /* A check still due, or a run cut short by a reset: one soak delay from now. */
        w->check_timer = true;
        w->check_at_ms = now->up_ms + (uint64_t)s->v[SETTING_SOAK_MIN] * 60000u;
        out->check_set = true;
        out->check_at_ms = w->check_at_ms;
    }
    refresh(w, now, out);
}

void watering_handle(watering_t *w, const watering_event_t *ev, const watering_now_t *now,
                     const settings_t *s, watering_out_t *out)
{
    memset(out, 0, sizeof *out);
    refresh(w, now, out);
    switch (ev->type) {
    case WATERING_EV_HOURLY:
        on_hourly(w, ev, now, s, out);
        break;
    case WATERING_EV_CHECK:
        on_check(w, ev, s, out);
        break;
    case WATERING_EV_PUMP_ENDED:
        on_pump_ended(w, ev, now, s, out);
        break;
    case WATERING_EV_MANUAL_START:
        on_manual_start(w, ev, s, out);
        break;
    case WATERING_EV_STOP:
        on_stop(w, ev, out);
        break;
    case WATERING_EV_ACK:
        on_ack(w, ev, out);
        break;
    case WATERING_EV_CLOCK_SET:
        break; /* refresh() did the work */
    }
}

void watering_get_saved(const watering_t *w, watering_saved_t *saved)
{
    memset(saved, 0, sizeof *saved);
    saved->fault = w->fault;
    saved->warning = w->warning;
    saved->check_due = w->check_due;
    for (int i = 0; i < WATERING_RUN_SLOTS; i++) {
        saved->run[i] = w->run[i].clock_s;
    }
}

const char *watering_log_name(watering_log_type_t t)
{
    switch (t) {
    case WATERING_LOG_SAMPLE_NOT_NEEDED: return "hourly reading: no watering needed";
    case WATERING_LOG_SAMPLE_BLOCKED: return "hourly reading: automatic watering not ready";
    case WATERING_LOG_SAMPLE_LIMITED: return "hourly reading: dry, daily limit reached";
    case WATERING_LOG_SAMPLE_TRIGGERED: return "hourly reading: dry, automatic watering starts";
    case WATERING_LOG_AUTO_DONE: return "automatic watering done, soak starts";
    case WATERING_LOG_AUTO_STOPPED: return "automatic watering stopped early";
    case WATERING_LOG_CHECK_OK: return "check: watering OK";
    case WATERING_LOG_CHECK_FAILED: return "check: watering failed, fault raised";
    case WATERING_LOG_WARNING_RAISED: return "daily-limit warning raised";
    case WATERING_LOG_WARNING_CLEARED: return "daily-limit warning cleared";
    case WATERING_LOG_FAULT_ACK: return "fault acknowledged";
    case WATERING_LOG_MANUAL_START: return "manual watering started";
    case WATERING_LOG_MANUAL_STOP: return "manual watering stopped";
    case WATERING_LOG_GUARD_STOP: return "pump guard stopped the run late";
    case WATERING_LOG_PUMP_FAILED: return "pump refused to start";
    case WATERING_LOG_STATE_LOST: return "watering state lost, fault raised";
    }
    return "?";
}

const char *watering_by_name(watering_by_t by)
{
    switch (by) {
    case WATERING_BY_C6: return "C6";
    case WATERING_BY_BUTTON: return "button";
    case WATERING_BY_HOST: return "Host";
    case WATERING_BY_CONSOLE: return "console";
    case WATERING_BY_OTHER: return "other";
    }
    return "?";
}

const char *watering_refusal_text(watering_refusal_t r)
{
    switch (r) {
    case WATERING_OK: return "OK";
    case WATERING_REFUSED_NO_AMOUNT: return "the watering amount is not set";
    case WATERING_REFUSED_BUSY: return "the pump is already running";
    case WATERING_REFUSED_NOT_RUNNING: return "the pump is not running";
    case WATERING_REFUSED_NO_FAULT: return "there is no fault to acknowledge";
    }
    return "?";
}
