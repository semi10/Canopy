/*
 * The clock's pure rules (System ADR-012, FW ADR-010), tested on the PC:
 * - which time sets are logged: the first set after the clock was lost, and a set
 *   that moves the clock by more than 2 s;
 * - the anchor kept in RTC memory across a reset: the time paired with the RTC
 *   timer's count, with a check value, so a reset other than a power cut restores it.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define CLOCK_MIN_UNIX 1767225600u /* 2026-01-01 00:00:00 UTC: an earlier time is refused */
#define CLOCK_JUMP_MS 2000         /* a set moving the clock by more than this is a jump */

typedef enum {
    CLOCK_SET_REFUSED, /* before CLOCK_MIN_UNIX: the clock is left as it was */
    CLOCK_SET_FIRST,   /* the clock was not set: log a TIME_SET record */
    CLOCK_SET_JUMP,    /* moved by more than 2 s: log a TIME_JUMP record */
    CLOCK_SET_ADJUST,  /* moved by 2 s or less: silent */
} clock_kind_t;

typedef struct {
    clock_kind_t kind;
    int64_t correction_ms; /* new time - old time (0 for FIRST and REFUSED) */
    int32_t correction_s;  /* the same in whole seconds, rounded, clamped to int32 */
} clock_set_result_t;

/* was_set and old_unix_us: the clock before the set. */
clock_set_result_t clock_rule(bool was_set, int64_t old_unix_us, uint32_t new_unix_s);

typedef struct {
    uint32_t magic;
    uint32_t check;   /* over magic and both times: random memory after a power-on fails it */
    uint64_t unix_us; /* the clock at the moment rtc_us was read */
    uint64_t rtc_us;  /* the RTC timer then (esp_rtc_get_time_us) */
} clock_anchor_t;

void clock_anchor_make(clock_anchor_t *a, uint64_t unix_us, uint64_t rtc_us);
void clock_anchor_clear(clock_anchor_t *a);

/* The clock now from a kept anchor and the RTC timer now. false if the anchor is
 * not valid, the RTC timer went back (it restarted), or the result is before
 * CLOCK_MIN_UNIX. */
bool clock_anchor_restore(const clock_anchor_t *a, uint64_t rtc_now_us, uint64_t *unix_us);
