/*
 * Pump time limit (System ADR-007, FW ADR-007). Its own header with no ESP-IDF
 * includes, so pure logic (settings_rules) and its PC tests can use it (FW ADR-005).
 */
#pragma once

/* Longest single run in milliseconds. pump_run_ms() refuses anything longer,
 * whoever asks. The settings keep a run to 500 ml, which takes 50 s at the
 * measured 10 ml/s; 75 s covers 500 ml down to 6.7 ml/s. */
#define PUMP_MAX_MS 75000u
