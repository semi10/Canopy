/*
 * Electra AC frames (FW Phase 6): pure logic, no ESP-IDF headers (FW ADR-005).
 *
 * The format was recorded from the AC's replacement remote on 2026-12-29 and
 * matches the one documented by github.com/barakwei/IRelectra. A frame is a
 * 34-bit code, sent most significant bit first and three times over:
 *
 *   bit 33      power: 1 = switch the power over (off to on, on to off)
 *   bits 32-30  mode
 *   bits 29-28  fan
 *   bit 25      swing
 *   bit 23      always 1 from this remote
 *   bits 22-19  temperature - 15
 *   bit 1       always 1
 *   others      0
 *
 * Each repeat is a 3-unit mark, a 3-unit space and the 34 bits in Manchester
 * code (0 = mark then space, 1 = space then mark, one unit each); a 4-unit mark
 * ends the frame. The unit is 981 us on the remote (221.8 ms for a frame).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IR_ELECTRA_BITS 34
#define IR_ELECTRA_UNIT_US 981u
#define IR_ELECTRA_REPEATS 3
#define IR_ELECTRA_TEMP_MIN 16
#define IR_ELECTRA_TEMP_MAX 30

/* Most durations a frame can have (neighbouring equal halves merge into one). */
#define IR_ELECTRA_RAW_MAX (IR_ELECTRA_REPEATS * (2 + 2 * IR_ELECTRA_BITS) + 1)

typedef enum {
    IR_ELECTRA_COOL = 1,
    IR_ELECTRA_HEAT = 2,
    IR_ELECTRA_AUTO = 3,
    IR_ELECTRA_DRY = 4,
    IR_ELECTRA_FAN = 5,
    IR_ELECTRA_OFF = 7, /* not on the remote; used by other projects, untested on this AC */
} ir_electra_mode_t;

typedef enum {
    IR_ELECTRA_FAN_LOW = 0,
    IR_ELECTRA_FAN_MED = 1,
    IR_ELECTRA_FAN_HIGH = 2,
    IR_ELECTRA_FAN_AUTO = 3,
} ir_electra_fan_t;

typedef struct {
    bool power_toggle;
    ir_electra_mode_t mode;
    ir_electra_fan_t fan;
    uint8_t temp_c;
    bool swing;
} ir_electra_t;

/* The 34-bit code for these settings, or 0 if one is out of range. */
uint64_t ir_electra_code(const ir_electra_t *ac);

/* Fill out with the frame's durations in us, mark first (see ir_codec.h).
 * Returns how many, or 0 if the code has more than 34 bits. */
size_t ir_electra_encode(uint64_t code, uint32_t out[IR_ELECTRA_RAW_MAX]);
