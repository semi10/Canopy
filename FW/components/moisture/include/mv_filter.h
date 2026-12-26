/* Averaging of moisture samples: pure logic, no ESP-IDF headers (FW ADR-005). */
#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * Sort mv[0..n) in place, drop the `trim` lowest and `trim` highest values and
 * return the rounded mean of the rest. Returns 0 if nothing is left
 * (n <= 2 * trim).
 */
uint16_t mv_trimmed_mean(uint16_t *mv, size_t n, size_t trim);
