/*
 * gesture: button gesture detector (FW ADR-004).
 * Pure logic, no ESP-IDF headers (FW ADR-005): the caller passes the raw pin
 * state and a millisecond clock, about every 10 ms. Unit-tested on the PC.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GESTURE_DEBOUNCE_MS   30   /* a new level counts after holding this long */
#define GESTURE_MULTI_GAP_MS 400   /* max pause between presses of a triple press */
#define GESTURE_HOLD_MS     2000   /* hold reported while still held */

typedef enum {
    GESTURE_NONE = 0,
    GESTURE_SHORT,   /* acknowledge fault / stop manual watering */
    GESTURE_HOLD,    /* 2 s hold: start manual watering */
    GESTURE_TRIPLE,  /* open the pairing window */
    GESTURE_PRESS,   /* a press that started with swallow set: stop the pump (FW ADR-009) */
} gesture_t;

typedef struct {
    bool raw;               /* last raw sample */
    uint32_t raw_since;     /* when raw last changed */
    bool pressed;           /* debounced level */
    uint32_t press_at;      /* debounced press time */
    uint32_t release_at;    /* debounced release time */
    uint8_t presses;        /* presses in the current sequence */
    bool hold_reported;     /* this press already gave GESTURE_HOLD */
    bool swallowing;        /* after a triple: ignore presses until a pause */
} gesture_detector_t;

/** Start released, with the clock at now_ms. */
void gesture_init(gesture_detector_t *d, uint32_t now_ms);

/**
 * Feed one sample (true = pressed). Returns at most one gesture per call.
 * swallow: if a press starts in this call, report it at once as GESTURE_PRESS and
 * make it part of no gesture; presses before it in the same sequence are dropped,
 * and later ones are ignored until a 400 ms pause, as after a triple press. The
 * button passes "the pump is running" (System ADR-011, rule 2).
 */
gesture_t gesture_update(gesture_detector_t *d, bool pressed, uint32_t now_ms, bool swallow);

const char *gesture_name(gesture_t g);

#ifdef __cplusplus
}
#endif
