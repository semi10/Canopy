#include "gesture.h"

#include <string.h>

/* All times are compared as unsigned differences, so the clock may wrap. */

void gesture_init(gesture_detector_t *d, uint32_t now_ms)
{
    memset(d, 0, sizeof(*d));
    d->raw_since = now_ms;
    d->release_at = now_ms;
}

static void end_sequence(gesture_detector_t *d)
{
    d->presses = 0;
    d->swallowing = false;
}

gesture_t gesture_update(gesture_detector_t *d, bool pressed, uint32_t now_ms, bool swallow)
{
    gesture_t out = GESTURE_NONE;

    /* 1. A sequence ends after a quiet pause while released. */
    if (!d->pressed && (d->presses > 0 || d->swallowing) &&
        now_ms - d->release_at >= GESTURE_MULTI_GAP_MS) {
        if (d->presses == 1 && !d->swallowing) {
            out = GESTURE_SHORT;
        }
        end_sequence(d); /* two presses: no action */
    }

    /* 2. Debounce. */
    if (pressed != d->raw) {
        d->raw = pressed;
        d->raw_since = now_ms;
    }
    if (d->raw != d->pressed && now_ms - d->raw_since >= GESTURE_DEBOUNCE_MS) {
        d->pressed = d->raw;
        if (d->pressed) {
            d->press_at = now_ms;
            d->hold_reported = false;
            if (swallow) {
                out = GESTURE_PRESS;
                d->presses = 0;
                d->swallowing = true;
            } else if (!d->swallowing && ++d->presses == 3) {
                out = GESTURE_TRIPLE;
                d->presses = 0;
                d->swallowing = true;
            }
        } else {
            d->release_at = now_ms;
            if (d->hold_reported) {
                end_sequence(d);
            }
        }
    }

    /* 3. Hold, reported while still held. Drops earlier short presses. */
    if (d->pressed && !d->hold_reported && !d->swallowing &&
        now_ms - d->press_at >= GESTURE_HOLD_MS) {
        d->hold_reported = true;
        d->presses = 0;
        out = GESTURE_HOLD;
    }
    return out;
}

const char *gesture_name(gesture_t g)
{
    switch (g) {
    case GESTURE_NONE:   return "none";
    case GESTURE_SHORT:  return "short press";
    case GESTURE_HOLD:   return "2 s hold";
    case GESTURE_TRIPLE: return "triple press";
    case GESTURE_PRESS:  return "press (stop)";
    }
    return "?";
}
