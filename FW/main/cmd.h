/*
 * Console command groups (FW ADR-005): hardware components have no console
 * code; each area registers its commands from a main/cmd_<area>.c file.
 */
#pragma once

#include "esp_err.h"

esp_err_t cmd_system_register(void); /* version, restart, heap, parts */
esp_err_t cmd_diag_register(void);   /* tasks, log_level, coredump, crash */
esp_err_t cmd_led_register(void);    /* led: blue and RGB LED modes */
esp_err_t cmd_ir_register(void);     /* ir: IR test frames */
esp_err_t cmd_moisture_register(void); /* moisture: sensor reading in mV */
esp_err_t cmd_pump_register(void);    /* pump: timed runs and stop */
esp_err_t cmd_settings_register(void); /* settings, set, calibrate */
esp_err_t cmd_water_register(void);    /* water, ack, status (through the app task) */
esp_err_t cmd_log_register(void);      /* log: read, fill, erase the flash log */
esp_err_t cmd_time_register(void);     /* time: show and set the clock */
esp_err_t cmd_ble_register(void);      /* ble: connections, bonds, pairing window */
