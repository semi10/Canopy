/* Joins the BLE component to the rest: what Status and Settings say, the commands, and
 * the blue LED. */
#pragma once

#include "esp_err.h"

/* Start BLE. After settings_init() (NVS) and app_start(). */
esp_err_t ble_app_start(void);
