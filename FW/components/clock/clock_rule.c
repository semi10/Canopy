/* The clock's pure rules (see clock_rule.h). */
#include "clock_rule.h"

#include <stddef.h>

#define ANCHOR_MAGIC 0x4B4C4343u /* "CCLK" */

clock_set_result_t clock_rule(bool was_set, int64_t old_unix_us, uint32_t new_unix_s)
{
    clock_set_result_t r = {.kind = CLOCK_SET_REFUSED};
    if (new_unix_s < CLOCK_MIN_UNIX) {
        return r;
    }
    if (!was_set) {
        r.kind = CLOCK_SET_FIRST;
        return r;
    }
    int64_t diff_us = (int64_t)new_unix_s * 1000000 - old_unix_us;
    r.correction_ms = diff_us >= 0 ? (diff_us + 500) / 1000 : -((-diff_us + 500) / 1000);
    int64_t s = r.correction_ms >= 0 ? (r.correction_ms + 500) / 1000 : -((-r.correction_ms + 500) / 1000);
    r.correction_s = s > INT32_MAX ? INT32_MAX : s < INT32_MIN ? INT32_MIN : (int32_t)s;
    bool jump = r.correction_ms > CLOCK_JUMP_MS || r.correction_ms < -CLOCK_JUMP_MS;
    r.kind = jump ? CLOCK_SET_JUMP : CLOCK_SET_ADJUST;
    return r;
}

/* FNV-1a over the magic and both times. */
static uint32_t anchor_check(const clock_anchor_t *a)
{
    uint64_t words[3] = {a->magic, a->unix_us, a->rtc_us};
    uint32_t h = 2166136261u;
    for (size_t w = 0; w < 3; w++) {
        for (int b = 0; b < 8; b++) {
            h ^= (uint8_t)(words[w] >> (8 * b));
            h *= 16777619u;
        }
    }
    return h;
}

void clock_anchor_make(clock_anchor_t *a, uint64_t unix_us, uint64_t rtc_us)
{
    a->magic = ANCHOR_MAGIC;
    a->unix_us = unix_us;
    a->rtc_us = rtc_us;
    a->check = anchor_check(a);
}

void clock_anchor_clear(clock_anchor_t *a)
{
    a->magic = 0;
    a->check = 0;
    a->unix_us = 0;
    a->rtc_us = 0;
}

bool clock_anchor_restore(const clock_anchor_t *a, uint64_t rtc_now_us, uint64_t *unix_us)
{
    if (a->magic != ANCHOR_MAGIC || a->check != anchor_check(a) || rtc_now_us < a->rtc_us) {
        return false;
    }
    uint64_t t = a->unix_us + (rtc_now_us - a->rtc_us);
    if (t < (uint64_t)CLOCK_MIN_UNIX * 1000000u || t / 1000000u > UINT32_MAX) {
        return false;
    }
    *unix_us = t;
    return true;
}
