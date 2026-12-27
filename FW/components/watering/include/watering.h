/*
 * watering: the automatic watering cycle (System ADR-007, ADR-011; FW ADR-009).
 * Pure logic, no ESP-IDF or FreeRTOS headers (FW ADR-005): the app task passes
 * every event with the time and the settings, and carries out the actions it
 * gets back. Unit-tested on the PC.
 *
 * The app task is the only caller. It must carry out the actions of one call
 * in this order: save the state, stop or start the pump, set or cancel the
 * check timer, then write the log records. Saving first means an automatic
 * run is stored before the pump starts (System ADR-011).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "settings_rules.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WATERING_RUN_SLOTS 4               /* the waterings-per-day ceiling (System ADR-007) */
#define WATERING_WINDOW_MS (24ull * 3600 * 1000) /* the rolling day (System ADR-011) */
#define WATERING_HOUR_MS (3600ull * 1000)  /* the hourly reading, from boot */

/* A stored run: empty, made before the clock was set, or its clock time in seconds. */
#define WATERING_RUN_EMPTY 0u
#define WATERING_RUN_BEFORE_CLOCK 1u

/* Time, as the app task reads it at each call. */
typedef struct {
    uint64_t up_ms;   /* uptime since this boot */
    uint32_t clock_s; /* clock time in seconds (Unix), 0 while the clock is not set */
} watering_now_t;

/* Who asked for something, or who ended a run. */
typedef enum {
    WATERING_BY_C6,      /* the C6 itself: automatic watering, or a run that ran its time */
    WATERING_BY_BUTTON,
    WATERING_BY_HOST,    /* BLE, Phase 5 */
    WATERING_BY_CONSOLE,
    WATERING_BY_OTHER,   /* the pump stopped without a stop request (the raw `pump` command) */
} watering_by_t;

/* How a pump run ended, as the pump module reports it. */
typedef enum {
    WATERING_PUMP_TIME_UP, /* the run's timer stopped it */
    WATERING_PUMP_STOPPED, /* pump_stop() */
    WATERING_PUMP_GUARD,   /* the guard's backstop stopped it, late (FW ADR-007) */
    WATERING_PUMP_FAILED,  /* pump_run_ms() refused to start it */
} watering_pump_end_t;

/* A moisture reading as the watering decision sees it. */
typedef struct {
    bool valid;  /* false: no valid % (not calibrated, or out of range) */
    uint8_t pct; /* 0-100, when valid */
} watering_reading_t;

typedef enum {
    WATERING_EV_HOURLY,       /* the hourly reading: reading */
    WATERING_EV_CHECK,        /* the check reading after the soak: reading */
    WATERING_EV_PUMP_ENDED,   /* the pump stopped: pump_end */
    WATERING_EV_MANUAL_START, /* by */
    WATERING_EV_STOP,         /* stop any run now: by */
    WATERING_EV_ACK,          /* acknowledge the fault: by */
    WATERING_EV_CLOCK_SET,    /* the Host set the clock (now.clock_s is set) */
} watering_ev_type_t;

typedef struct {
    watering_ev_type_t type;
    watering_reading_t reading;
    watering_pump_end_t pump_end;
    watering_by_t by;
} watering_event_t;

/* Why a command was refused. */
typedef enum {
    WATERING_OK,
    WATERING_REFUSED_NO_AMOUNT,   /* the watering amount is not set */
    WATERING_REFUSED_BUSY,        /* the pump is already running */
    WATERING_REFUSED_NOT_RUNNING, /* stop, but the pump is not running */
    WATERING_REFUSED_NO_FAULT,    /* acknowledge, but there is no fault */
} watering_refusal_t;

/* What happened, for the log (Phase 4) and the console. */
typedef enum {
    WATERING_LOG_SAMPLE_NOT_NEEDED, /* hourly: above critical */
    WATERING_LOG_SAMPLE_BLOCKED,    /* hourly: no valid %, or dry but automatic watering is not ready */
    WATERING_LOG_SAMPLE_LIMITED,    /* hourly: dry, but the daily limit is used up */
    WATERING_LOG_SAMPLE_TRIGGERED,  /* hourly: dry, an automatic run starts */
    WATERING_LOG_AUTO_DONE,         /* the automatic run ended; the soak starts */
    WATERING_LOG_AUTO_STOPPED,      /* the automatic run was stopped early (by); no check */
    WATERING_LOG_CHECK_OK,          /* the check reads above critical */
    WATERING_LOG_CHECK_FAILED,      /* the check reads at or below critical, or no valid %: fault */
    WATERING_LOG_WARNING_RAISED,    /* the daily-limit warning */
    WATERING_LOG_WARNING_CLEARED,
    WATERING_LOG_FAULT_ACK,         /* by */
    WATERING_LOG_MANUAL_START,      /* by */
    WATERING_LOG_MANUAL_STOP,       /* by (WATERING_BY_C6: it ran its time) */
    WATERING_LOG_GUARD_STOP,        /* the pump's guard ended a run, late */
    WATERING_LOG_PUMP_FAILED,       /* the pump refused to start */
    WATERING_LOG_STATE_LOST,        /* the saved state was lost: fault raised */
} watering_log_type_t;

typedef struct {
    watering_log_type_t type;
    watering_by_t by;
} watering_log_t;

#define WATERING_MAX_LOG 4

/* The actions of one call. */
typedef struct {
    bool save;              /* the saved state changed: store it (first) */
    bool pump_stop;
    uint32_t pump_start_ms; /* 0: don't start */
    bool check_set;         /* set the check timer to fire at check_at_ms (uptime) */
    uint64_t check_at_ms;
    bool check_cancel;
    watering_refusal_t refused;
    uint8_t n_log;
    watering_log_t log[WATERING_MAX_LOG];
} watering_out_t;

/* What is kept in NVS across a reboot (System ADR-011). */
typedef struct {
    bool fault;
    bool warning;   /* the daily-limit warning */
    bool check_due; /* set when an automatic run starts, cleared by its check or an early stop */
    uint32_t run[WATERING_RUN_SLOTS]; /* WATERING_RUN_EMPTY, _BEFORE_CLOCK, or clock time */
    bool lost; /* not stored: set at load when the state was lost (Phase 3 review) */
} watering_saved_t;

typedef enum {
    WATERING_PUMP_IDLE,
    WATERING_PUMP_AUTO,
    WATERING_PUMP_MANUAL,
} watering_pump_t;

/* The cycle. Opaque in use: read it with the functions below. */
typedef struct {
    bool fault, warning, check_due;
    bool check_timer;    /* the check timer is set */
    uint64_t check_at_ms;
    watering_pump_t pump;
    bool stop_requested;
    watering_by_t stop_by;
    struct {
        uint32_t clock_s; /* as saved */
        bool this_boot;   /* started in this boot: up_ms is its start */
        uint64_t up_ms;
    } run[WATERING_RUN_SLOTS];
} watering_t;

/*
 * Start from the saved state at boot. A check still due is set for one soak
 * delay from now (System ADR-011). Pass zeroes for a C6 with nothing saved.
 * saved->lost raises the fault: what was lost may have been a fault, a check
 * due or the day's runs, so automatic watering waits for an acknowledgement.
 */
void watering_init(watering_t *w, const watering_saved_t *saved, const watering_now_t *now,
                   const settings_t *s, watering_out_t *out);

/* Handle one event. *out is cleared first. */
void watering_handle(watering_t *w, const watering_event_t *ev, const watering_now_t *now,
                     const settings_t *s, watering_out_t *out);

/* The state to store when out->save is set. */
void watering_get_saved(const watering_t *w, watering_saved_t *saved);

/* Automatic runs counted in the last 24 hours. */
uint8_t watering_runs_24h(const watering_t *w, const watering_now_t *now);

/* Why automatic watering would not start a run now, as bits (0: ready). */
#define WATERING_BLOCK_OFF            (1u << 0) /* the switch is Off */
#define WATERING_BLOCK_NO_AMOUNT      (1u << 1)
#define WATERING_BLOCK_NOT_CALIBRATED (1u << 2)
#define WATERING_BLOCK_OUT_OF_RANGE   (1u << 3) /* the last reading had no valid % */
#define WATERING_BLOCK_FAULT          (1u << 4)
#define WATERING_BLOCK_DAILY_LIMIT    (1u << 5)
#define WATERING_BLOCK_BUSY           (1u << 6) /* the pump runs, or a check is still due */

/* last_out_of_range: the last reading was outside the valid range (with calibration set). */
uint32_t watering_blockers(const watering_t *w, const watering_now_t *now, const settings_t *s,
                           bool last_out_of_range);

const char *watering_log_name(watering_log_type_t t);
const char *watering_by_name(watering_by_t by);
const char *watering_refusal_text(watering_refusal_t r);

#ifdef __cplusplus
}
#endif
