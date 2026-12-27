/*
 * button: the NanoC6 button on GPIO9 (System OVERVIEW, Button; FW task 1.6).
 * A task reads the pin every 10 ms and runs the gesture detector (gesture.h).
 * GPIO9 is also the boot strap pin: held at power-up it enters download mode.
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "gesture.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Called from the button task for every gesture. Keep it short; don't block. */
typedef void (*button_cb_t)(gesture_t gesture);

/** Asked every poll (10 ms), from the button task: should a press that starts now be
 *  swallowed and reported as GESTURE_PRESS (see gesture_update)? May be NULL. */
typedef bool (*button_swallow_cb_t)(void);

/** Configure GPIO9 and start the button task. Call once. */
esp_err_t button_start(button_cb_t cb, button_swallow_cb_t swallow);

#ifdef __cplusplus
}
#endif
