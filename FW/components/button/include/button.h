/*
 * button: the NanoC6 button on GPIO9 (System OVERVIEW, Button; FW task 1.6).
 * A task reads the pin every 10 ms and runs the gesture detector (gesture.h).
 * GPIO9 is also the boot strap pin: held at power-up it enters download mode.
 */
#pragma once

#include "esp_err.h"
#include "gesture.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Called from the button task for every gesture. Keep it short; don't block. */
typedef void (*button_cb_t)(gesture_t gesture);

/** Configure GPIO9 and start the button task. Call once. */
esp_err_t button_start(button_cb_t cb);

#ifdef __cplusplus
}
#endif
